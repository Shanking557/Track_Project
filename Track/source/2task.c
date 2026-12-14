#include "2task.h"
#include "head.h"
#include "Driver/calibration.h"
#include "Driver/icm20608.h"
#include "source/param.h"
#include "source/uart.h"
#include "ti/driverlib/dl_gpio.h"
#include "Fusion/Fusion_app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**********************************/
// PB15/PB16参数串口命令：
// START\r\n，开始发送数据帧
// STOP\r\n，停止发送数据帧
// SET x xxx\r\n，设置Sx的阈值为xxx
// GET\r\n，读取全部阈值
// SAVE\r\n，保存结果
// RESET\r\n，恢复默认阈值
/**********************************/

typedef struct {
    uint8_t track;                              /**< 当前循迹位图 */
    float yaw;                                  /**< 当前航向角，单位度 */
    uint16_t adc[TRACK_SENSOR_COUNT];           /**< s1～s8当前ADC采样输出 */
} UartSnapshot;

static float g_imu_yaw;

#define TRACK_GPIOA_MASK  (GPIO_LEDS_s1_PIN | GPIO_LEDS_s2_PIN | \
                           GPIO_LEDS_s3_PIN | GPIO_LEDS_s4_PIN)

#define TRACK_GPIOB_MASK  (GPIO_LEDS_s5_PIN | GPIO_LEDS_s6_PIN | \
                           GPIO_LEDS_s7_PIN | GPIO_LEDS_s8_PIN)

/**
 * @brief 使用两个端口掩码批量刷新八路低有效循迹LED。
 * @param track_value 当前循迹位图快照。
 */
static void Led_update(uint8_t track_value)
{
    const uint32_t gpio_a_value =
        (uint32_t) ((uint8_t) ~track_value & 0x0FU) << 8U;
    const uint32_t gpio_b_value =
        (uint32_t) ((uint8_t) ~(track_value >> 4U) & 0x0FU) << 6U;

    DL_GPIO_writePinsVal(
        GPIOA,
        TRACK_GPIOA_MASK,
        gpio_a_value
    );                                              // 一次更新PA8～PA11
    DL_GPIO_writePinsVal(
        GPIOB,
        TRACK_GPIOB_MASK,
        gpio_b_value
    );                                              // bit4～bit7依次更新s5～s8
}

/**
 * @brief 周期显示当前八路循迹位图。
 */
void Led_task(void *pvParameters)
{
    (void) pvParameters;

    while (1) {
        const uint8_t track_now = track;             // 两个GPIO端口使用同一份位图快照

        Led_update(track_now);                       // 任务层只执行一次显示更新命令
        vTaskDelay(pdMS_TO_TICKS(10));              // LED以100 Hz刷新  ？这么快？
    }
}

/**
 * @brief 原子复制UART发送所需的循迹、航向角和八路ADC快照。
 * @param snapshot 快照输出地址。
 */
static void Uart_snapshot_get(UartSnapshot *snapshot)
{
    if (snapshot == NULL) {
        return;
    }

    taskENTER_CRITICAL();
    snapshot->track = track;                         // 保存同一临界区内的循迹位图
    snapshot->yaw = g_imu_yaw;                       // 避免读取到更新一半的float
    snapshot->adc[0] = adc0[0];                      // ADC0依次对应s1～s4
    snapshot->adc[1] = adc0[1];
    snapshot->adc[2] = adc0[2];
    snapshot->adc[3] = adc0[3];
    snapshot->adc[4] = adc1[0];                      // ADC1依次对应s5～s8
    snapshot->adc[5] = adc1[1];
    snapshot->adc[6] = adc1[2];
    snapshot->adc[7] = adc1[3];
    taskEXIT_CRITICAL();
}

/**
 * @brief 将航向角转换为单位0.01度的有符号16位整数。
 * @param yaw 航向角，单位度。
 * @return 四舍五入后的定点角度。
 */
static int16_t Uart_yaw_convert(float yaw)
{
    float scaled = yaw * 100.0f;                    // 协议规定保留两位小数

    if (scaled >= 0.0f) {
        scaled += 0.5f;                             // 正数四舍五入
    } else {
        scaled -= 0.5f;                             // 负数四舍五入
    }

    return (int16_t) scaled;
}

/**
 * @brief 计算CRC-8/ATM校验。
 * @param data 待校验数据首地址。
 * @param length 数据字节数。
 * @return 多项式0x07、初值0x00的CRC8结果。
 */
static uint8_t Uart_crc8(const uint8_t *data, uint8_t length)
{
    uint8_t crc = 0U;
    uint8_t i;

    for (i = 0U; i < length; i++) {
        uint8_t bit;

        crc ^= data[i];                              // 当前字节从CRC高位进入
        for (bit = 0U; bit < 8U; bit++) {
            crc = ((crc & 0x80U) != 0U) ?
                (uint8_t) ((crc << 1U) ^ 0x07U) :
                (uint8_t) (crc << 1U);              // 按CRC-8/ATM多项式逐位推进
        }
    }

    return crc;
}

/**
 * @brief 发送一帧循迹位图和航向角二进制数据。
 * @param snapshot 待发送数据快照。
 */
static void Uart_frame_send(const UartSnapshot *snapshot)
{
    uint8_t frame[6];
    const uint16_t yaw_raw = (uint16_t) Uart_yaw_convert(snapshot->yaw);

    frame[0] = 0xAAU;                                // 固定帧头
    frame[1] = 3U;                                   // TRACK、YAW_L、YAW_H共3字节
    frame[2] = snapshot->track;                      // 八路循迹位图
    frame[3] = (uint8_t) yaw_raw;                    // 航向角低8位
    frame[4] = (uint8_t) (yaw_raw >> 8U);            // 航向角高8位
    frame[5] = Uart_crc8(&frame[1], 4U);             // CRC覆盖长度和全部载荷

    (void) Uart_data_send(
        frame,
        (uint16_t) sizeof(frame)
    );                                              // 0x00模式从PA28发送完整固定帧
}

static Calibration calibration;

static void cal_process(const UartSnapshot *snapshot)
{
    Calibration *c = &calibration;
    if (cal_step(c, snapshot->adc)) {
        uint16_t old[8];
        taskENTER_CRITICAL();
        for (unsigned i=0; i<8; ++i) {
            old[i] = TRACK_THRESHOLD[i];
            TRACK_THRESHOLD[i] = c->threshold[i];
        }
        taskEXIT_CRITICAL();
        ParamStatus result = Param_save();
        if (result != PARAM_STATUS_OK && result != PARAM_STATUS_UNCHANGED) {
            taskENTER_CRITICAL();
            for (unsigned i=0; i<8; ++i) TRACK_THRESHOLD[i] = old[i];
            taskEXIT_CRITICAL();
            c->state = CAL_FLASH;
        }
    }
    if (c->state && c->ticks % 10U == 0U) {
        unsigned duration = c->state == CAL_WHITE ? WHITE_TICKS :
                            c->state == CAL_SWEEP ? SWEEP_TICKS : RESULT_TICKS;
        uint8_t msg[6] = {0xAA,0xC1,c->state,(uint8_t)((duration-c->ticks+99)/100),c->failed,0};
        msg[5] = Uart_crc8(&msg[1],4U);
        (void)Uart_data_send(msg,sizeof(msg));
    }
}

/**
 * @brief 通过PA28发送八路ADC采样值文本。
 * @param snapshot 待发送数据快照。
 */
static void Uart_adc_send(const UartSnapshot *snapshot)
{
    char text[80];
    int length;

    if (snapshot == NULL) {
        return;
    }

    length = snprintf(
        text,
        sizeof(text),
        "s1:%u s2:%u s3:%u s4:%u s5:%u s6:%u s7:%u s8:%u\r\n",
        (unsigned int) snapshot->adc[0],
        (unsigned int) snapshot->adc[1],
        (unsigned int) snapshot->adc[2],
        (unsigned int) snapshot->adc[3],
        (unsigned int) snapshot->adc[4],
        (unsigned int) snapshot->adc[5],
        (unsigned int) snapshot->adc[6],
        (unsigned int) snapshot->adc[7]
    );

    if ((length > 0) && (length < (int) sizeof(text))) {
        (void) Uart_data_send(
            (const uint8_t *) text,
            (uint16_t) length
        );                                          // ADC文本仍只从PA28发送
    }
}

/**
 * @brief 发送一条ASCII命令应答。
 * @param text 以空字符结尾的应答文本。
 */
static void Uart_reply(const char *text)
{
    if (text != NULL) {
        (void) Uart_param_send(
            (const uint8_t *) text,
            (uint16_t) strlen(text)
        );                                          // PB15只返回参数命令应答
    }
}

/**
 * @brief 解析SET命令中的通道和阈值。
 * @param command 完整命令文本。
 * @param channel 通道下标输出，范围0～7。
 * @param threshold 阈值输出，范围0～4095。
 * @return true 命令格式和数值范围有效。
 * @return false 命令不可执行。
 */
static bool Uart_set_parse(const char *command,
                           uint8_t *channel,
                           uint16_t *threshold)
{
    const char *cursor;
    char *end;
    unsigned long channel_value;
    unsigned long threshold_value;

    if ((command == NULL) || (channel == NULL) || (threshold == NULL) ||
        (strncmp(command, "SET ", 4U) != 0)) {
        return false;
    }

    cursor = command + 4;
    channel_value = strtoul(cursor, &end, 10);
    if (end == cursor) {
        return false;
    }

    while (*end == ' ') {
        end++;                                      // 允许两个数字之间存在多个空格
    }

    cursor = end;
    threshold_value = strtoul(cursor, &end, 10);
    if (end == cursor) {
        return false;
    }

    while (*end == ' ') {
        end++;                                      // 忽略命令末尾空格
    }

    if ((*end != '\0') ||
        (channel_value < 1UL) ||
        (channel_value > TRACK_SENSOR_COUNT) ||
        (threshold_value > TRACK_THRESHOLD_MAX)) {
        return false;
    }

    *channel = (uint8_t) (channel_value - 1UL);
    *threshold = (uint16_t) threshold_value;
    return true;
}

/**
 * @brief 回复当前八路循迹阈值。
 */
static void Uart_threshold_reply(void)
{
    uint16_t threshold[TRACK_SENSOR_COUNT];
    char reply[64];
    int length;
    uint8_t index;

    taskENTER_CRITICAL();
    for (index = 0U; index < TRACK_SENSOR_COUNT; index++) {
        threshold[index] = TRACK_THRESHOLD[index];
    }
    taskEXIT_CRITICAL();

    length = snprintf(
        reply,
        sizeof(reply),
        "THR %u %u %u %u %u %u %u %u\r\n",
        (unsigned int) threshold[0],
        (unsigned int) threshold[1],
        (unsigned int) threshold[2],
        (unsigned int) threshold[3],
        (unsigned int) threshold[4],
        (unsigned int) threshold[5],
        (unsigned int) threshold[6],
        (unsigned int) threshold[7]
    );

    if ((length > 0) && (length < (int) sizeof(reply))) {
        (void) Uart_param_send(
            (const uint8_t *) reply,
            (uint16_t) length
        );
    } else {
        Uart_reply("ERR GET\r\n");
    }
}

/**
 * @brief 执行一条串口参数命令并发送应答。
 * @param command 以空字符结尾的命令文本。
 * @param output_enabled PA28周期输出开关。
 */
static void Uart_command_run(const char *command, bool *output_enabled)
{
    ParamStatus status;
    uint8_t channel;
    uint16_t threshold;

    if ((command == NULL) || (output_enabled == NULL)) {
        return;
    }

    if (strcmp(command, "STOP") == 0) {
        *output_enabled = false;                     // 暂停PA28周期输出，两个RX仍继续工作
        Uart_reply("OK STOP\r\n");
        return;
    }

    if (strcmp(command, "START") == 0) {
        Uart_reply("OK START\r\n");                  // 先回复文本，再恢复PA28周期输出
        *output_enabled = true;
        return;
    }

    if (Uart_set_parse(command, &channel, &threshold)) {
        taskENTER_CRITICAL();
        TRACK_THRESHOLD[channel] = threshold;        // SET只修改运行值，SAVE才写Flash
        taskEXIT_CRITICAL();
        Uart_reply("OK SET\r\n");
        return;
    }

    if (strcmp(command, "SAVE") == 0) {
        status = Param_save();
        Uart_reply(
            ((status == PARAM_STATUS_OK) ||
             (status == PARAM_STATUS_UNCHANGED)) ?
                "OK SAVE\r\n" :
                "ERR SAVE\r\n"
        );
        return;
    }

    if (strcmp(command, "RESET") == 0) {
        status = Param_reset();
        Uart_reply(
            (status == PARAM_STATUS_OK) ?
                "OK RESET\r\n" :
                "ERR RESET\r\n"
        );
        return;
    }

    if (strcmp(command, "GET") == 0) {
        Uart_threshold_reply();
        return;
    }

    Uart_reply(
        (strncmp(command, "SET", 3U) == 0) ?
            "ERR SET\r\n" :
            "ERR CMD\r\n"
    );
}

/**
 * @brief 从PA28固定100 Hz发送所选内容，并处理PB15/PB16参数串口命令。
 * @details PA31收到0x00选择二进制帧，收到0xAE选择八路ADC采样值文本。
 * @details 参数串口支持STOP、START、GET、SET、SAVE和RESET，命令以回车或换行结束。
 * @note SET只修改RAM；SAVE和RESET会阻塞执行Flash操作。
 */
void Uart_task(void *pvParameters)
{
    UartSnapshot snapshot = {0};
    TickType_t last_wake_time = xTaskGetTickCount();
    char command[UART_COMMAND_SIZE];
    uint32_t handled = 0;
    bool output_enabled = true;                     // 上电默认保持100 Hz连续输出

    (void) pvParameters;

    while (1) {
        uint32_t requests = Uart_cal_requests();
        if (requests != handled) {
            handled = requests;
            if (output_enabled && !calibration.state && Uart_data_mode_get() == UART_DATA_FRAME)
                cal_begin(&calibration);
        }
        if (Uart_command_get(command, (uint8_t) sizeof(command))) {
            if (calibration.state)
                Uart_param_send((const uint8_t *)"BUSY\r\n", 6);
            else
                Uart_command_run(command, &output_enabled);
        }

        if (output_enabled) {
            Uart_snapshot_get(&snapshot);
            if (Uart_data_mode_get() == UART_DATA_ADC) {
                calibration.state = CAL_IDLE;
                Uart_adc_send(&snapshot);            // 0xAE模式发送s1～s8文本
            } else {
                cal_process(&snapshot);
                Uart_frame_send(&snapshot);          // 0x00模式保持原6字节帧
            }
            DL_GPIO_togglePins(
                GPIO_LEDS_RUN_LED_PORT,
                GPIO_LEDS_RUN_LED_PIN
            );                                      // 仅在PA28实际输出时翻转运行灯
        }

        vTaskDelayUntil(
            &last_wake_time,
            pdMS_TO_TICKS(10U)
        );
    }
}

/**
 * @brief 周期启动IMU异步读取，等待I2C中断后执行Fusion解算。
 * @note I2C中断只接收数据和释放信号量，浮点解算始终留在任务上下文。
 */
void Fusion_task(void *pvParameters)
{
    ICM20608_RawData raw;
    TickType_t last_wake_time = xTaskGetTickCount();

    (void) pvParameters;

    while (1) {
        if (ICM20608_ReadStart()) {
            if (I2c_done_wait()) {//XXXX
                if (ICM20608_ReadGet(&raw)) {
                    const float yaw = Fusion_Update(&raw); // 完整新样本才进入100 Hz解算

                    taskENTER_CRITICAL();
                    g_imu_yaw = yaw;                       // 发布最新航向角供UART发送
                    taskEXIT_CRITICAL();
                }
            }
        }

        vTaskDelayUntil(
            &last_wake_time,
            pdMS_TO_TICKS(10)
        );                                              // 每10 ms只启动一次I2C读取
    }
}
