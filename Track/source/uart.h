#ifndef __UART_H__
#define __UART_H__

#include <stdbool.h>
#include <stdint.h>

#define UART_COMMAND_SIZE (32U)
#define UART_TIMEOUT      (100000U)

/** @brief PA28 数据串口输出模式。 */
typedef enum {
    UART_DATA_FRAME = 0x00U, /**< 原 AA 03 二进制数据帧 */
    UART_DATA_ADC = 0xAEU    /**< s1～s8 ADC 采样值文本 */
} UartDataMode;

/**
 * @brief 初始化 PA28/PA31 数据 UART 和 PB15/PB16 参数 UART 的接收状态。
 */
void Uart_init(void);

/**
 * @brief 读取 PA28 数据串口当前输出模式。
 * @return UART_DATA_FRAME 或 UART_DATA_ADC。
 */
UartDataMode Uart_data_mode_get(void);
uint32_t Uart_cal_requests(void);

/**
 * @brief 通过 PA28 数据 UART 发送一段连续数据。
 * @param data 待发送数据地址。
 * @param length 数据字节数。
 * @return true 发送完成。
 * @return false 参数错误或等待超时。
 */
bool Uart_data_send(const uint8_t *data, uint16_t length);

/**
 * @brief 通过 PB15 参数 UART 发送一段连续数据。
 * @param data 待发送数据地址。
 * @param length 数据字节数。
 * @return true 发送完成。
 * @return false 参数错误或等待超时。
 */
bool Uart_param_send(const uint8_t *data, uint16_t length);

/**
 * @brief 读取一条由回车或换行结束的串口命令。
 * @param command 命令输出缓冲区。
 * @param size 输出缓冲区大小。
 * @return true 已消费一行输入；有效命令已复制，空字符串表示该行被拒绝。
 * @return false 当前没有完整命令或调用参数错误。
 */
bool Uart_command_get(char *command, uint8_t size);

#endif
