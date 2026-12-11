#include "Driver/icm20608.h"
#include "Fusion/Fusion_app.h"
#include "source/delay.h"
#include "ti/driverlib/dl_i2c.h"
#include "ti/driverlib/dl_uart.h"
#include "ti_msp_dl_config.h"
#include "source/app_main.h"
#include "source/param.h"
#include "source/uart.h"

/**
 * @brief 初始化Track硬件、传感器和FreeRTOS应用。
 * @return 调度器异常返回时返回0。
 */
int main(void)
{
    SYSCFG_DL_init();

    (void) Param_init();                             // 开启中断前恢复八路循迹阈值

    NVIC_EnableIRQ(ADC12_0_INST_INT_IRQN);
    NVIC_EnableIRQ(ADC12_1_INST_INT_IRQN);

    DL_ADC12_enableConversions(ADC12_1_INST);
    DL_ADC12_enableConversions(ADC12_0_INST);

    DL_TimerA_startCounter(TIMER_0_INST);

    Fusion_Init();

    while(!ICM20608_Init());

    DL_I2C_clearInterruptStatus(
        I2C_1_INST,
        DL_I2C_INTERRUPT_CONTROLLER_TX_DONE |
        DL_I2C_INTERRUPT_CONTROLLER_RX_DONE |
        DL_I2C_INTERRUPT_CONTROLLER_RXFIFO_TRIGGER |
        DL_I2C_INTERRUPT_CONTROLLER_NACK |
        DL_I2C_INTERRUPT_CONTROLLER_ARBITRATION_LOST
    );

    NVIC_ClearPendingIRQ(I2C_1_INST_INT_IRQN);
    NVIC_EnableIRQ(I2C_1_INST_INT_IRQN);

    Uart_init();                                    // 开启两个UART的接收中断和输出模式控制

    app_main();
    return 0;
}
