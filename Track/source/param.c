#include "param.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "Driver/flash/flash.h"
#include "Driver/track.h"
#include "ti/devices/msp/msp.h"

#define PARAM_MAGIC             (0x314B5254UL)       /**< 内存中对应ASCII字符串TRK1 */
#define PARAM_VERSION           (4U)
#define PARAM_THRESHOLD_BYTES   (TRACK_SENSOR_COUNT * sizeof(uint16_t))

/**
 * @brief 写入 EEPROM Type A 数据区的 Track 参数记录。
 */
typedef struct {
    uint32_t magic;                                 /**< 数据类型标识 */
    uint16_t version;                               /**< 数据结构版本 */
    uint16_t length;                                /**< 有效阈值数据长度 */
    uint16_t threshold[TRACK_SENSOR_COUNT];         /**< s1～s8循迹阈值 */
    uint32_t crc;                                   /**< 业务数据CRC-32 */
    uint32_t reserved[7];                           /**< 后续参数扩展空间 */
} ParamRecord;

static ParamRecord g_param_saved;
static bool g_param_saved_valid;
static ParamStatus g_param_status = PARAM_STATUS_DEFAULT;

_Static_assert(
    sizeof(ParamRecord) == FLASH_DATA_SIZE,
    "Parameter record must fill one Flash payload"
);

/**
 * @brief 保存当前全局中断状态并关闭中断。
 * @return 调用前的PRIMASK状态。
 */
static uint32_t Param_irq_lock(void)
{
    const uint32_t primask = __get_PRIMASK();

    __disable_irq();                                // 防止任务切换时阈值只更新一部分
    return primask;
}

/**
 * @brief 恢复参数复制前的全局中断状态。
 * @param primask Param_irq_lock()保存的PRIMASK状态。
 */
static void Param_irq_restore(uint32_t primask)
{
    if ((primask & 1U) == 0U) {
        __enable_irq();
    }
}

/**
 * @brief 计算标准CRC-32/ISO-HDLC校验值。
 * @param data 待校验数据地址。
 * @param length 待校验字节数。
 * @return CRC-32校验结果。
 */
static uint32_t Param_crc(const uint8_t *data, uint32_t length)
{
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t index;

    for (index = 0U; index < length; index++) {
        uint8_t bit;

        crc ^= data[index];                          // 当前字节从CRC低位进入
        for (bit = 0U; bit < 8U; bit++) {
            if ((crc & 1U) != 0U) {
                crc = (crc >> 1U) ^ 0xEDB88320UL;   // 反射形式CRC-32多项式
            } else {
                crc >>= 1U;
            }
        }
    }

    return ~crc;
}

/**
 * @brief 将八路循迹阈值恢复为默认值。
 */
static void Param_default(void)
{
    const uint32_t irq_state = Param_irq_lock();
    uint8_t index;

    for (index = 0U; index < TRACK_SENSOR_COUNT; index++) {
        TRACK_THRESHOLD[index] = TRACK_DEFAULT_THRESHOLDS[index];
    }

    Param_irq_restore(irq_state);
}

/**
 * @brief 根据当前循迹阈值生成一条待写入记录。
 * @param record 记录输出地址。
 * @return true 参数有效并成功生成记录。
 * @return false 存在超出12位ADC范围的阈值。
 */
static bool Param_build(ParamRecord *record)
{
    const uint32_t irq_state = Param_irq_lock();
    uint8_t index;
    bool valid = true;

    memset(record, 0xFF, sizeof(*record));           // 预留字段保持擦除态便于后续扩展
    record->magic = PARAM_MAGIC;
    record->version = PARAM_VERSION;
    record->length = (uint16_t) PARAM_THRESHOLD_BYTES;

    for (index = 0U; index < TRACK_SENSOR_COUNT; index++) {
        record->threshold[index] = TRACK_THRESHOLD[index];
        if (record->threshold[index] > TRACK_THRESHOLD_MAX) {
            valid = false;                          // 非法阈值不允许写入Flash
        }
    }

    Param_irq_restore(irq_state);

    if (!valid) {
        return false;
    }

    record->crc = Param_crc(
        (const uint8_t *) record,
        (uint32_t) offsetof(ParamRecord, crc)
    );                                              // CRC覆盖版本和全部有效阈值
    return true;
}

/**
 * @brief 检查一条 Flash 参数记录是否完整有效。
 * @param record 待检查记录地址。
 * @return true 记录格式、范围和CRC均正确。
 * @return false 记录不可使用。
 */
static bool Param_valid(const ParamRecord *record)
{
    uint8_t index;
    uint32_t crc;

    if ((record->magic != PARAM_MAGIC) ||
        (record->version != PARAM_VERSION) ||
        (record->length != (uint16_t) PARAM_THRESHOLD_BYTES)) {
        return false;
    }

    crc = Param_crc(
        (const uint8_t *) record,
        (uint32_t) offsetof(ParamRecord, crc)
    );
    if (record->crc != crc) {
        return false;
    }

    for (index = 0U; index < TRACK_SENSOR_COUNT; index++) {
        if (record->threshold[index] > TRACK_THRESHOLD_MAX) {
            return false;
        }
    }

    return true;
}

/**
 * @brief 将一条有效记录应用到循迹驱动阈值。
 * @param record 已通过Param_valid()检查的参数记录。
 */
static void Param_apply(const ParamRecord *record)
{
    const uint32_t irq_state = Param_irq_lock();
    uint8_t index;

    for (index = 0U; index < TRACK_SENSOR_COUNT; index++) {
        TRACK_THRESHOLD[index] = record->threshold[index];
    }

    Param_irq_restore(irq_state);
}

/**
 * @brief 将 Flash 硬件层错误转换为参数模块状态。
 * @param status Flash硬件层状态。
 * @return 对应的ParamStatus。
 */
static ParamStatus Param_flash_status(FlashStatus status)
{
    if (status == FLASH_STATUS_CONTEXT_ERROR) {
        return PARAM_STATUS_CONTEXT_ERROR;
    }

    return PARAM_STATUS_FLASH_ERROR;
}

/**
 * @brief 初始化参数模块并将有效阈值加载到循迹驱动。
 * @return 参数初始化状态。
 */
ParamStatus Param_init(void)
{
    ParamRecord record;
    FlashStatus flash_status;
    ParamStatus save_status;

    Param_default();                                // 任何Flash错误下都有可用的安全默认阈值
    g_param_saved_valid = false;

    flash_status = Flash_init();
    if (flash_status == FLASH_STATUS_OK) {
        flash_status = Flash_read(&record, sizeof(record));
        if (flash_status != FLASH_STATUS_OK) {
            g_param_status = Param_flash_status(flash_status);
            return g_param_status;
        }

        if (Param_valid(&record)) {
            Param_apply(&record);
            g_param_saved = record;
            g_param_saved_valid = true;
            g_param_status = PARAM_STATUS_OK;
            return g_param_status;
        }
    } else if (flash_status != FLASH_STATUS_EMPTY) {
        g_param_status = Param_flash_status(flash_status);
        return g_param_status;
    }

    save_status = Param_save();                     // 空白或损坏记录用默认值建立新记录
    if ((save_status == PARAM_STATUS_OK) ||
        (save_status == PARAM_STATUS_UNCHANGED)) {
        g_param_status = PARAM_STATUS_DEFAULT;
    } else {
        g_param_status = save_status;
    }

    return g_param_status;
}

/**
 * @brief 保存当前八路循迹阈值。
 * @return 参数保存状态。
 */
ParamStatus Param_save(void)
{
    ParamRecord record;
    FlashStatus flash_status;

    if (!Param_build(&record)) {
        g_param_status = PARAM_STATUS_DATA_ERROR;
        return g_param_status;
    }

    if (g_param_saved_valid &&
        (memcmp(&record, &g_param_saved, sizeof(record)) == 0)) {
        g_param_status = PARAM_STATUS_UNCHANGED;     // 内容未变化时不消耗Flash寿命
        return g_param_status;
    }

    flash_status = Flash_write(&record, sizeof(record));
    if (flash_status != FLASH_STATUS_OK) {
        g_param_status = Param_flash_status(flash_status);
        return g_param_status;
    }

    g_param_saved = record;
    g_param_saved_valid = true;
    g_param_status = PARAM_STATUS_OK;
    return g_param_status;
}

/**
 * @brief 恢复默认循迹阈值并写入 Flash。
 * @return 参数恢复状态。
 */
ParamStatus Param_reset(void)
{
    ParamStatus status;

    Param_default();
    status = Param_save();
    if (status == PARAM_STATUS_UNCHANGED) {
        status = PARAM_STATUS_OK;                   // Flash中已经是默认值也视为恢复成功
        g_param_status = status;
    }

    return status;
}

/**
 * @brief 获取最近一次参数操作状态。
 * @return 最近一次ParamStatus。
 */
ParamStatus Param_status(void)
{
    return g_param_status;
}
