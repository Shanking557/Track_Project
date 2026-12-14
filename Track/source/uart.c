#include "uart.h"

#include <stddef.h>

#include "ti/driverlib/dl_uart_main.h"
#include "ti_msp_dl_config.h"

#define UART_RX_ERROR_MASK (DL_UART_INTERRUPT_OVERRUN_ERROR | \
                            DL_UART_INTERRUPT_PARITY_ERROR  | \
                            DL_UART_INTERRUPT_FRAMING_ERROR | \
                            DL_UART_INTERRUPT_NOISE_ERROR)

#define UART_RX_BUFFER_SIZE (128U)
#define UART_RX_BUFFER_MASK (UART_RX_BUFFER_SIZE - 1U)
#define UART_RX_NEXT(index) ((uint8_t) (((index) + 1U) & UART_RX_BUFFER_MASK))

static volatile uint8_t g_uart_rx_buffer[UART_RX_BUFFER_SIZE];
static volatile uint8_t g_uart_rx_head;
static volatile uint8_t g_uart_rx_tail;
static volatile bool g_uart_rx_overflow;
static volatile uint32_t cal_requests;
static bool cal_prefix;

uint32_t Uart_cal_requests(void) { return cal_requests; }

static volatile uint8_t g_uart_data_mode = (uint8_t) UART_DATA_FRAME;

/**
 * @brief 保存当前全局中断状态并关闭中断。
 * @return 调用前的 PRIMASK 状态。
 */
static uint32_t Uart_irq_lock(void)
{
    const uint32_t primask = __get_PRIMASK();

    __disable_irq();                                // 防止任务复制命令时被UART ISR改写
    return primask;
}

/**
 * @brief 恢复读取命令前的全局中断状态。
 * @param primask Uart_irq_lock()保存的PRIMASK状态。
 */
static void Uart_irq_restore(uint32_t primask)
{
    if ((primask & 1U) == 0U) {
        __enable_irq();
    }
}

/**
 * @brief 将一个接收字节放入命令环形缓冲区。
 * @param data UART收到的原始字节。
 */
static void Uart_rx_push(uint8_t data)
{
    uint8_t next;

    if ((data != '\r') && (data != '\n') &&
        ((data < 0x20U) || (data > 0x7EU))) {
        return;
    }

    next = UART_RX_NEXT(g_uart_rx_head);
    if (next == g_uart_rx_tail) {
        g_uart_rx_overflow = true;                  // 缓冲满时报告错误，不执行截断命令
        return;
    }

    g_uart_rx_buffer[g_uart_rx_head] = data;
    g_uart_rx_head = next;                          // 发布一个完整接收字节
}

/**
 * @brief 初始化 PA28/PA31 数据 UART 和 PB15/PB16 参数 UART 的接收状态。
 */
void Uart_init(void)
{
    g_uart_rx_head = 0U;
    g_uart_rx_tail = 0U;
    g_uart_rx_overflow = false;
    g_uart_data_mode = (uint8_t) UART_DATA_FRAME;    // 上电默认发送原二进制帧

    DL_UART_clearInterruptStatus(
        UART_0_INST,
        DL_UART_INTERRUPT_RX | UART_RX_ERROR_MASK
    );
    DL_UART_enableInterrupt(
        UART_0_INST,
        DL_UART_INTERRUPT_RX | UART_RX_ERROR_MASK
    );                                              // PA31只接收单字节输出模式命令
    NVIC_ClearPendingIRQ(UART_0_INST_INT_IRQN);
    NVIC_EnableIRQ(UART_0_INST_INT_IRQN);

    DL_UART_clearInterruptStatus(
        UART_PARAM_INST,
        DL_UART_INTERRUPT_RX | UART_RX_ERROR_MASK
    );                                              // 清除上电阶段可能残留的接收状态
    DL_UART_enableInterrupt(
        UART_PARAM_INST,
        DL_UART_INTERRUPT_RX | UART_RX_ERROR_MASK
    );                                              // ISR只收集命令，Flash操作留在任务中
    NVIC_ClearPendingIRQ(UART_PARAM_INST_INT_IRQN);
    NVIC_EnableIRQ(UART_PARAM_INST_INT_IRQN);
}

/**
 * @brief UART0数据口接收中断，根据单字节命令切换PA28输出内容。
 * @note 0xAE选择ADC文本，0x00恢复原二进制帧；其他字节直接忽略。
 */
void UART_0_INST_IRQHandler(void)
{
    DL_UART_IIDX interrupt;
    uint8_t data;

    do {
        interrupt = DL_UART_Main_getPendingInterrupt(UART_0_INST);
        switch (interrupt) {
            case DL_UART_MAIN_IIDX_RX:
                while (DL_UART_Main_receiveDataCheck(UART_0_INST, &data)) {
                    if (cal_prefix && data == 0x35U) ++cal_requests;
                    cal_prefix = (data == 0xCAU);
                    if ((data == (uint8_t) UART_DATA_FRAME) ||
                        (data == (uint8_t) UART_DATA_ADC)) {
                        g_uart_data_mode = data;     // 单字节写入，任务可直接原子读取
                    }
                }
                break;

            case DL_UART_MAIN_IIDX_OVERRUN_ERROR:
            case DL_UART_MAIN_IIDX_PARITY_ERROR:
            case DL_UART_MAIN_IIDX_FRAMING_ERROR:
            case DL_UART_MAIN_IIDX_NOISE_ERROR:
                cal_prefix = false;
                break;                              // 丢弃线路错误，不改变当前输出模式

            default:
                break;
        }
    } while (interrupt != DL_UART_MAIN_IIDX_NO_INTERRUPT);
}

/**
 * @brief UART2参数口接收中断，将ASCII命令字节放入环形缓冲区。
 * @note 支持回车、换行或CRLF结尾；中断内不解析命令、不操作Flash。
 */
void UART_PARAM_INST_IRQHandler(void)
{
    DL_UART_IIDX interrupt;
    uint8_t data;

    do {
        interrupt = DL_UART_Main_getPendingInterrupt(UART_PARAM_INST);
        switch (interrupt) {
            case DL_UART_MAIN_IIDX_RX:
                while (DL_UART_Main_receiveDataCheck(
                           UART_PARAM_INST,
                           &data
                       )) {
                    Uart_rx_push(data);              // FIFO数据逐字节进入命令环形缓冲区
                }
                break;

            case DL_UART_MAIN_IIDX_OVERRUN_ERROR:
            case DL_UART_MAIN_IIDX_PARITY_ERROR:
            case DL_UART_MAIN_IIDX_FRAMING_ERROR:
            case DL_UART_MAIN_IIDX_NOISE_ERROR:
                g_uart_rx_overflow = true;          // 任务统一丢弃可能损坏的整行命令
                break;

            default:
                break;
        }
    } while (interrupt != DL_UART_MAIN_IIDX_NO_INTERRUPT);
}

/**
 * @brief 通过指定 UART 发送一段连续数据。
 * @param uart UART 外设寄存器地址。
 * @param data 待发送数据地址。
 * @param length 数据字节数。
 * @return true 发送完成。
 * @return false 参数错误或等待超时。
 */
static bool Uart_write(UART_Regs *uart,
                       const uint8_t *data,
                       uint16_t length)
{
    uint16_t index;
    uint32_t timeout;

    if ((uart == NULL) || (data == NULL) || (length == 0U)) {
        return false;
    }

    for (index = 0U; index < length; index++) {
        timeout = UART_TIMEOUT;
        while (DL_UART_isTXFIFOFull(uart)) {
            if (--timeout == 0U) {
                return false;
            }
        }
        DL_UART_transmitData(uart, data[index]);
    }

    timeout = UART_TIMEOUT;
    while (DL_UART_isBusy(uart)) {
        if (--timeout == 0U) {
            return false;
        }
    }

    return true;
}

/**
 * @brief 通过 PA28 数据 UART 发送一段连续数据。
 * @param data 待发送数据地址。
 * @param length 数据字节数。
 * @return true 发送完成。
 * @return false 参数错误或等待超时。
 */
bool Uart_data_send(const uint8_t *data, uint16_t length)
{
    return Uart_write(UART_0_INST, data, length);
}

/**
 * @brief 读取 PA28 数据串口当前输出模式。
 * @return UART_DATA_FRAME 或 UART_DATA_ADC。
 */
UartDataMode Uart_data_mode_get(void)
{
    return (UartDataMode) g_uart_data_mode;
}

/**
 * @brief 通过 PB15 参数 UART 发送一段连续数据。
 * @param data 待发送数据地址。
 * @param length 数据字节数。
 * @return true 发送完成。
 * @return false 参数错误或等待超时。
 */
bool Uart_param_send(const uint8_t *data, uint16_t length)
{
    return Uart_write(UART_PARAM_INST, data, length);
}

/**
 * @brief 读取一条由回车或换行结束的串口命令。
 * @param command 命令输出缓冲区。
 * @param size 输出缓冲区大小。
 * @return true 已消费一行输入；有效命令已复制，空字符串表示该行被拒绝。
 * @return false 当前没有完整命令或调用参数错误。
 */
bool Uart_command_get(char *command, uint8_t size)
{
    uint32_t irq_state;
    uint8_t scan;
    uint8_t data;
    uint8_t length;
    uint8_t index;
    bool found = false;
    bool too_long = false;

    if ((command == NULL) || (size == 0U)) {
        return false;
    }

    irq_state = Uart_irq_lock();
    if (g_uart_rx_overflow) {
        g_uart_rx_tail = g_uart_rx_head;             // 丢弃可能被截断或线路错误的数据
        g_uart_rx_overflow = false;
        command[0] = '\0';
        Uart_irq_restore(irq_state);
        return true;                                 // 交给任务回复ERR CMD
    }

    while (g_uart_rx_tail != g_uart_rx_head) {
        data = g_uart_rx_buffer[g_uart_rx_tail];
        if ((data != '\r') && (data != '\n')) {
            break;
        }
        g_uart_rx_tail = UART_RX_NEXT(g_uart_rx_tail); // 跳过CRLF和空行
    }

    if (g_uart_rx_tail == g_uart_rx_head) {
        Uart_irq_restore(irq_state);
        return false;
    }

    scan = g_uart_rx_tail;
    while (scan != g_uart_rx_head) {
        data = g_uart_rx_buffer[scan];
        if ((data == '\r') || (data == '\n')) {
            found = true;
            break;
        }
        scan = UART_RX_NEXT(scan);
    }

    if (!found) {
        Uart_irq_restore(irq_state);
        return false;                                // 保留未结束的命令等待后续字节
    }

    length = 0U;
    index = g_uart_rx_tail;
    while (index != scan) {
        if (length < (uint8_t) (size - 1U)) {
            command[length] = (char) g_uart_rx_buffer[index];
            length++;
        } else {
            too_long = true;                         // 整行仍会被消费，但禁止执行截断内容
        }
        index = UART_RX_NEXT(index);
    }

    g_uart_rx_tail = UART_RX_NEXT(scan);             // 消费命令和本次行结束符
    if (too_long) {
        command[0] = '\0';
    } else {
        command[length] = '\0';
    }

    Uart_irq_restore(irq_state);
    return true;
}
