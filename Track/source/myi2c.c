#include "myi2c.h"

#include "FreeRTOS.h"
#include "semphr.h"
#include "ti/driverlib/dl_i2c.h"
#include "ti_msp_dl_config.h"

#include <stddef.h>

volatile uint8_t i2c_read_state = 0U;

static SemaphoreHandle_t i2c_done_semaphore;
static volatile uint8_t  i2c_read_addr;
static uint8_t * volatile i2c_read_buf;
static volatile uint16_t i2c_read_len;
static volatile uint16_t i2c_read_count;

/**
 * @brief 在I2C终态中断中释放完成信号量。
 * @note 仅允许从I2C_1_INST_IRQHandler调用。
 */
static void I2c_done_give(void)
{
    BaseType_t higher_priority_task_woken = pdFALSE; // 记录是否唤醒更高优先级任务

    if (i2c_done_semaphore != NULL) {
        (void) xSemaphoreGiveFromISR(
            i2c_done_semaphore,
            &higher_priority_task_woken
        );                                           // 通知Fusion任务本次传输已结束
        portYIELD_FROM_ISR(higher_priority_task_woken); // 必要时在退出中断后立即切换任务
    }
}

/**
 * @brief 创建I2C完成二值信号量。
 * @return 创建成功或此前已经创建返回true，否则返回false。
 */
bool I2c_sync_init(void)
{
    if (i2c_done_semaphore != NULL) {
        return true;                                 // 防止重复初始化造成信号量泄漏
    }

    i2c_done_semaphore = xSemaphoreCreateBinary();   // 初始为空，等待第一次I2C终态中断
    return i2c_done_semaphore != NULL;
}

/**
 * @brief 阻塞等待一次异步I2C传输进入完成或错误状态。
 * @return 收到终态信号返回true，信号量未初始化返回false。
 */
bool I2c_done_wait(void)
{
    if (i2c_done_semaphore == NULL) {
        return false;
    }

    return xSemaphoreTake(
        i2c_done_semaphore,
        portMAX_DELAY
    ) == pdTRUE;
}

void myI2C_ReadByte(uint8_t addr, uint8_t reg, uint8_t *data){
    myI2C_ReadBytes(addr, reg, data, 1);
}

void myI2C_ReadBytes(uint8_t addr, uint8_t reg, uint8_t *buf, uint16_t len){
    while (DL_I2C_getControllerStatus(I2C_1_INST) &
           DL_I2C_CONTROLLER_STATUS_BUSY_BUS);                                          // 等待总线空闲

    DL_I2C_flushControllerTXFIFO(I2C_1_INST);
    DL_I2C_flushControllerRXFIFO(I2C_1_INST);                                           // 清空接收发送寄存器

    DL_I2C_clearInterruptStatus(
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE |
        DL_I2C_INTERRUPT_CONTROLLER_RX_DONE
    );                                                                                  // 清空上次传输完成标志

    DL_I2C_fillControllerTXFIFO(I2C_1_INST, &reg, 1);                                   // 写寄存器地址
    DL_I2C_startControllerTransferAdvanced(
        I2C_1_INST,
        addr,
        DL_I2C_CONTROLLER_DIRECTION_TX,
        1,
        DL_I2C_CONTROLLER_START_ENABLE,
        DL_I2C_CONTROLLER_STOP_DISABLE,
        DL_I2C_CONTROLLER_ACK_DISABLE
    );                                                                                  // 高级发送寄存器地址，包含start和ack

    while (!(DL_I2C_getRawInterruptStatus(                                              // 等TX发完
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE
    )));

    DL_I2C_clearInterruptStatus(                                                        // 清发送标志
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE
    );

    DL_I2C_startControllerTransferAdvanced(
        I2C_1_INST,
        addr,
        DL_I2C_CONTROLLER_DIRECTION_RX,
        len,
        DL_I2C_CONTROLLER_START_ENABLE,
        DL_I2C_CONTROLLER_STOP_ENABLE,
        DL_I2C_CONTROLLER_ACK_DISABLE
    );                                                                                  // 读数据和最后发stop和nack

    for(uint16_t i = 0; i < len; i++ ){
        while(DL_I2C_isControllerRXFIFOEmpty(I2C_1_INST));
        buf[i] = DL_I2C_receiveControllerData(I2C_1_INST);
    }

    while (!(DL_I2C_getRawInterruptStatus(                                              // 等RX发完还有STOP
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_RX_DONE
    )));

    DL_I2C_clearInterruptStatus(                                                        // 清接收标志
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_RX_DONE
    );
}

void myI2C_WriteByte(uint8_t addr,
                     uint8_t reg,
                     uint8_t data)
{
    uint8_t txData[2] = {
        reg,
        data
    };

    /* 等待总线空闲 */
    while (DL_I2C_getControllerStatus(I2C_1_INST) &
           DL_I2C_CONTROLLER_STATUS_BUSY_BUS);

    DL_I2C_flushControllerTXFIFO(I2C_1_INST);

    DL_I2C_clearInterruptStatus(
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE
    );

    /* 寄存器地址 + 数据，一共两个字节 */
    DL_I2C_fillControllerTXFIFO(
        I2C_1_INST,
        txData,
        2U
    );

    /*
     * START
     * 设备地址 + W
     * 寄存器地址
     * 数据
     * STOP
     */
    DL_I2C_startControllerTransferAdvanced(
        I2C_1_INST,
        addr,
        DL_I2C_CONTROLLER_DIRECTION_TX,
        2U,
        DL_I2C_CONTROLLER_START_ENABLE,
        DL_I2C_CONTROLLER_STOP_ENABLE,
        DL_I2C_CONTROLLER_ACK_DISABLE
    );

    while (!(DL_I2C_getRawInterruptStatus(
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE
    )));

    DL_I2C_clearInterruptStatus(
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE
    );

    while (DL_I2C_getControllerStatus(I2C_1_INST) &
           DL_I2C_CONTROLLER_STATUS_BUSY_BUS);
}

void myI2C_WriteBytes(uint8_t addr, uint8_t reg, uint8_t *buf, uint16_t len){
    while (DL_I2C_getControllerStatus(I2C_1_INST) &
           DL_I2C_CONTROLLER_STATUS_BUSY_BUS);                                          // 等待总线空闲

    DL_I2C_flushControllerTXFIFO(I2C_1_INST);                                           // 清空发送寄存器

    DL_I2C_clearInterruptStatus(
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE
    );                                                                                  // 清空上次传输完成标志

    DL_I2C_transmitControllerData(I2C_1_INST, reg);                                     // 写寄存器地址

    uint16_t queued = DL_I2C_fillControllerTXFIFO(I2C_1_INST, buf, len);                                  // 写寄存器地址

    DL_I2C_startControllerTransferAdvanced(
        I2C_1_INST,
        addr,
        DL_I2C_CONTROLLER_DIRECTION_TX,
        len + 1,
        DL_I2C_CONTROLLER_START_ENABLE,
        DL_I2C_CONTROLLER_STOP_ENABLE,
        DL_I2C_CONTROLLER_ACK_DISABLE
    );                                                                                  // 高级发送寄存器地址，包含start和ack

    while (queued < len) {                                                              // 减去每次成功发送的字节长度，并发送剩下的
        queued += DL_I2C_fillControllerTXFIFO(
            I2C_1_INST,
            &buf[queued],
            len - queued
        );
    }

    while (!(DL_I2C_getRawInterruptStatus(                                              // 等发完
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE
    )));

    DL_I2C_clearInterruptStatus(                                                        // 清发送标志
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE
    );

     while (DL_I2C_getControllerStatus(I2C_1_INST) &
           DL_I2C_CONTROLLER_STATUS_BUSY_BUS);                                          // 等释放总线
}

/**
 * @brief 启动一次非阻塞I2C连续读取。
 * @param addr I2C从机7位地址。
 * @param reg 起始寄存器地址。
 * @param buf 接收数据缓冲区。
 * @param len 连续读取字节数。
 * @return 成功把传输交给中断状态机返回true，参数无效或总线忙返回false。
 * @note 函数启动传输后立即返回，数据由I2C中断接收。
 */
bool I2c_read_start(uint8_t addr,
                    uint8_t reg,
                    uint8_t *buf,
                    uint16_t len)
{
    if ((buf == NULL) || (len == 0U)) {
        return false;
    }

    /* 上一次数据未处理或传输仍在进行。 */
    if ((i2c_read_state != 0U) &&
        (i2c_read_state != 4U)) {
        return false;
    }

    /* 总线忙时立即返回，不循环等待。 */
    if (DL_I2C_getControllerStatus(I2C_1_INST) &
        DL_I2C_CONTROLLER_STATUS_BUSY_BUS) {
        return false;
    }

    DL_I2C_flushControllerTXFIFO(I2C_1_INST);
    DL_I2C_flushControllerRXFIFO(I2C_1_INST);

    DL_I2C_clearInterruptStatus(
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE |
        DL_I2C_INTERRUPT_CONTROLLER_RX_DONE |
        DL_I2C_INTERRUPT_CONTROLLER_RXFIFO_TRIGGER |
        DL_I2C_INTERRUPT_CONTROLLER_NACK |
        DL_I2C_INTERRUPT_CONTROLLER_ARBITRATION_LOST
    );

    i2c_read_addr  = addr;
    i2c_read_buf   = buf;
    i2c_read_len   = len;
    i2c_read_count = 0U;
    i2c_read_state = 1U;

    DL_I2C_fillControllerTXFIFO(
        I2C_1_INST,
        &reg,
        1U
    );

    /* 发送寄存器地址，不产生STOP。 */
    DL_I2C_startControllerTransferAdvanced(
        I2C_1_INST,
        addr,
        DL_I2C_CONTROLLER_DIRECTION_TX,
        1U,
        DL_I2C_CONTROLLER_START_ENABLE,
        DL_I2C_CONTROLLER_STOP_DISABLE,
        DL_I2C_CONTROLLER_ACK_DISABLE
    );

    return true;                                    // 传输已交给I2C中断状态机继续处理
}

/**
 * @brief I2C1控制器中断处理函数。
 */
void I2C_1_INST_IRQHandler(void)
{
    switch (DL_I2C_getPendingInterrupt(I2C_1_INST)) {
        case DL_I2C_IIDX_CONTROLLER_TX_DONE:
            if (i2c_read_state == 1U) {
                i2c_read_state = 2U;                 // 寄存器地址已发送，进入接收阶段

                DL_I2C_startControllerTransferAdvanced(
                    I2C_1_INST,
                    i2c_read_addr,
                    DL_I2C_CONTROLLER_DIRECTION_RX,
                    i2c_read_len,
                    DL_I2C_CONTROLLER_START_ENABLE,
                    DL_I2C_CONTROLLER_STOP_ENABLE,
                    DL_I2C_CONTROLLER_ACK_DISABLE
                );                                  // 重复START读取目标寄存器数据
            }
            break;

        case DL_I2C_IIDX_CONTROLLER_RXFIFO_TRIGGER:
            if (i2c_read_state == 2U) {
                while (!DL_I2C_isControllerRXFIFOEmpty(
                    I2C_1_INST
                )) {
                    const uint8_t value =
                        DL_I2C_receiveControllerData(
                            I2C_1_INST
                        );

                    if (i2c_read_count < i2c_read_len) {
                        i2c_read_buf[i2c_read_count++] = value;
                    }
                }
            }
            break;

        case DL_I2C_IIDX_CONTROLLER_RX_DONE:
            if (i2c_read_state == 2U) {
                while (!DL_I2C_isControllerRXFIFOEmpty(
                    I2C_1_INST
                )) {
                    const uint8_t value =
                        DL_I2C_receiveControllerData(
                            I2C_1_INST
                        );

                    if (i2c_read_count < i2c_read_len) {
                        i2c_read_buf[i2c_read_count++] = value;
                    }
                }

                if (i2c_read_count == i2c_read_len) {
                    i2c_read_state = 3U;             // 完整帧等待Fusion任务消费
                } else {
                    i2c_read_state = 4U;             // 长度异常，下一周期重新读取
                }
                I2c_done_give();                    // 每次传输只产生一个终态信号
            }
            break;

        case DL_I2C_IIDX_CONTROLLER_NACK:
        case DL_I2C_IIDX_CONTROLLER_ARBITRATION_LOST:
            if ((i2c_read_state == 1U) ||
                (i2c_read_state == 2U)) {
                DL_I2C_resetControllerTransfer(
                    I2C_1_INST
                );                                  // 终止当前失败的异步传输

                i2c_read_state = 4U;
                I2c_done_give();                    // 同一传输只通知一次错误终态
            }
            break;

        default:
            break;
    }
}
