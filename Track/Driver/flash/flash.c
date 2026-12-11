#include "flash.h"

#include <stdbool.h>
#include <string.h>

#include "ti/eeprom/emulation_type_a/eeprom_emulation_type_a.h"

#define FLASH_MAIN_END    (0x00020000UL)
#define FLASH_SECTOR_SIZE (1024UL)
#define FLASH_WORD_COUNT  (FLASH_DATA_SIZE / sizeof(uint32_t))

static uint32_t g_flash_buffer[FLASH_WORD_COUNT];
static bool g_flash_ready;
static bool g_flash_has_record;

_Static_assert(
    FLASH_DATA_SIZE == EEPROM_EMULATION_DATA_SIZE,
    "Flash payload size must match EEPROM Type A"
);
_Static_assert(
    (FLASH_DATA_SIZE % sizeof(uint32_t)) == 0U,
    "Flash payload must be word aligned"
);
_Static_assert(
    (EEPROM_EMULATION_ADDRESS % FLASH_SECTOR_SIZE) == 0U,
    "Flash parameter area must start at a sector boundary"
);
_Static_assert(
    (EEPROM_EMULATION_ADDRESS +
        EEPROM_EMULATION_SECTOR_ACCOUNT * FLASH_SECTOR_SIZE) == FLASH_MAIN_END,
    "Flash parameter area must occupy the last two sectors"
);

/**
 * @brief 保存当前全局中断状态并关闭中断。
 * @return 调用前的 PRIMASK 状态。
 */
static uint32_t Flash_irq_lock(void)
{
    const uint32_t primask = __get_PRIMASK();

    __disable_irq();                                // Flash同Bank操作期间禁止进入Flash中的ISR
    __DSB();                                        // 等待前序总线访问完成
    __ISB();                                        // 立即应用新的中断状态
    return primask;
}

/**
 * @brief 恢复进入 Flash 临界区之前的全局中断状态。
 * @param primask Flash_irq_lock()保存的PRIMASK状态。
 */
static void Flash_irq_restore(uint32_t primask)
{
    __DSB();                                        // 确保Flash操作完成后再恢复中断
    __ISB();
    if ((primask & 1U) == 0U) {
        __enable_irq();                             // 调用前允许中断时才重新开启
    }
}

/**
 * @brief 在需要时擦除上一活动扇区。
 * @return Flash 擦除状态。
 */
static FlashStatus Flash_erase_pending(void)
{
    if (!gEEPROMTypeAEraseFlag) {
        return FLASH_STATUS_OK;                     // 当前扇区未满，无需擦除
    }

    if (!EEPROM_TypeA_eraseLastSector()) {
        return FLASH_STATUS_ERASE_ERROR;            // 保留标志，下一次写入前继续重试
    }

    gEEPROMTypeAEraseFlag = false;                  // 擦除成功后允许继续追加记录
    return FLASH_STATUS_OK;
}

/**
 * @brief 初始化片内 Flash 参数区并恢复最近一条有效记录。
 * @return Flash 初始化状态。
 */
FlashStatus Flash_init(void)
{
    uint32_t irq_state;
    uint32_t init_state;

    if (__get_IPSR() != 0U) {
        return FLASH_STATUS_CONTEXT_ERROR;          // 擦写接口禁止从中断中调用
    }

    if (g_flash_ready) {
        return g_flash_has_record ?
            FLASH_STATUS_OK :
            FLASH_STATUS_EMPTY;                    // 重复初始化时直接返回已有状态
    }

    memset(g_flash_buffer, 0xFF, sizeof(g_flash_buffer));

    irq_state = Flash_irq_lock();
    init_state = EEPROM_TypeA_init(g_flash_buffer); // 搜索、恢复或格式化两个保留扇区
    Flash_irq_restore(irq_state);

    if (init_state != EEPROM_EMULATION_INIT_OK) {
        return FLASH_STATUS_INIT_ERROR;
    }

    g_flash_ready = true;
    g_flash_has_record = gEEPROMTypeASearchFlag;    // 空白区初始化后仍没有活动记录

    return g_flash_has_record ?
        FLASH_STATUS_OK :
        FLASH_STATUS_EMPTY;
}

/**
 * @brief 从 RAM 缓冲区读取最近一次成功写入的 Flash 数据。
 * @param data 数据输出地址。
 * @param length 读取字节数。
 * @return Flash 读取状态。
 */
FlashStatus Flash_read(void *data, uint32_t length)
{
    if ((data == NULL) || (length == 0U) || (length > FLASH_DATA_SIZE)) {
        return FLASH_STATUS_ARGUMENT_ERROR;
    }

    if (!g_flash_ready) {
        return FLASH_STATUS_NOT_READY;
    }

    if (!g_flash_has_record) {
        return FLASH_STATUS_EMPTY;
    }

    memcpy(data, g_flash_buffer, length);            // 读取只访问RAM，不触发Flash擦写
    return FLASH_STATUS_OK;
}

/**
 * @brief 将一块数据追加为新的 Flash 参数记录。
 * @param data 待保存数据地址。
 * @param length 写入字节数。
 * @return Flash 写入状态。
 */
FlashStatus Flash_write(const void *data, uint32_t length)
{
    uint32_t write_buffer[FLASH_WORD_COUNT];
    uint32_t irq_state;
    uint32_t write_state;
    FlashStatus status;
    bool write_done = false;

    if ((data == NULL) || (length == 0U) || (length > FLASH_DATA_SIZE)) {
        return FLASH_STATUS_ARGUMENT_ERROR;
    }

    if (__get_IPSR() != 0U) {
        return FLASH_STATUS_CONTEXT_ERROR;          // 防止ISR内执行毫秒级擦写
    }

    if (!g_flash_ready) {
        return FLASH_STATUS_NOT_READY;
    }

    memset(write_buffer, 0xFF, sizeof(write_buffer));
    memcpy(write_buffer, data, length);              // Flash API要求源数据位于对齐的RAM缓冲区

    irq_state = Flash_irq_lock();

    status = Flash_erase_pending();                  // 优先补做上次未完成的扇区擦除
    if (status == FLASH_STATUS_OK) {
        write_state = EEPROM_TypeA_writeData(write_buffer);
        if (write_state == EEPROM_EMULATION_WRITE_OK) {
            write_done = true;                      // 新记录已经进入Active状态
            status = Flash_erase_pending();          // 扇区写满后立即释放旧扇区
        } else {
            status = FLASH_STATUS_WRITE_ERROR;
        }
    }

    Flash_irq_restore(irq_state);

    if (write_done) {
        memcpy(g_flash_buffer, write_buffer, sizeof(g_flash_buffer));
        g_flash_has_record = true;                  // 即使旧扇区擦除失败，新记录仍然有效
    }

    return status;
}
