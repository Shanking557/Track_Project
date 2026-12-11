#include "app_main.h"
#include "head.h"

/**
 * @brief 创建Track应用任务并启动FreeRTOS调度器。
 */
void app_main(void)
{
    BaseType_t ret;
    const bool i2c_sync_ready = I2c_sync_init();     // 创建动作不能依赖configASSERT是否启用

    configASSERT(i2c_sync_ready);                    // 调试配置下立即暴露堆或创建失败
    if (!i2c_sync_ready) {
        return;                                     // 无信号量时禁止启动会永久阻塞的Fusion任务
    }

    ret = xTaskCreate(
        Led_task,
        "LED",
        configMINIMAL_STACK_SIZE,
        NULL,
        tskIDLE_PRIORITY + 1,
        NULL
    );
    configASSERT(ret == pdPASS);

    ret = xTaskCreate(
        Fusion_task,
        "Fusion",
        configMINIMAL_STACK_SIZE * 4,
        NULL,
        tskIDLE_PRIORITY + 2,
        NULL
    );
    configASSERT(ret == pdPASS);

    ret = xTaskCreate(
        Uart_task,
        "UART",
        configMINIMAL_STACK_SIZE * 5,
        NULL,
        tskIDLE_PRIORITY + 1,
        NULL
    );
    configASSERT(ret == pdPASS);

    vTaskStartScheduler();                           // 正常情况下函数不会返回

    while (1) {
        /* 调度器启动失败时停留在安全空循环。 */
    }
}
