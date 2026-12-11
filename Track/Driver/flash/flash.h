#ifndef FLASH_H
#define FLASH_H

#include <stdint.h>

/** @brief EEPROM Type A 单条记录可供业务使用的数据字节数。 */
#define FLASH_DATA_SIZE (56U)

/**
 * @brief Flash 硬件层状态。
 */
typedef enum {
    FLASH_STATUS_OK = 0,
    FLASH_STATUS_EMPTY,
    FLASH_STATUS_NOT_READY,
    FLASH_STATUS_ARGUMENT_ERROR,
    FLASH_STATUS_CONTEXT_ERROR,
    FLASH_STATUS_INIT_ERROR,
    FLASH_STATUS_WRITE_ERROR,
    FLASH_STATUS_ERASE_ERROR
} FlashStatus;

/**
 * @brief 初始化片内 Flash 参数区并恢复最近一条有效记录。
 * @return Flash 初始化状态。
 * @retval FLASH_STATUS_OK 已恢复有效记录。
 * @retval FLASH_STATUS_EMPTY 参数区为空，可以写入第一条记录。
 * @retval FLASH_STATUS_CONTEXT_ERROR 在中断上下文中调用。
 * @retval FLASH_STATUS_INIT_ERROR Flash 参数区初始化失败。
 */
FlashStatus Flash_init(void);

/**
 * @brief 从 RAM 缓冲区读取最近一次成功写入的 Flash 数据。
 * @param data 数据输出地址。
 * @param length 读取字节数，不得超过 FLASH_DATA_SIZE。
 * @return Flash 读取状态。
 */
FlashStatus Flash_read(void *data, uint32_t length);

/**
 * @brief 将一块数据追加为新的 Flash 参数记录。
 * @param data 待保存数据地址。
 * @param length 写入字节数，不得超过 FLASH_DATA_SIZE。
 * @return Flash 写入状态。
 * @note 本函数会阻塞并短暂关闭中断，只能在任务或主循环上下文调用。
 */
FlashStatus Flash_write(const void *data, uint32_t length);

#endif
