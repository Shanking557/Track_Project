#include "icm20608.h"
#include "source/delay.h"
#include "source/myi2c.h"

#include <stddef.h>

static uint8_t icm_read_buf[14]; // 异步I2C中断持续写入的模块静态缓冲区

bool ICM20608_Init(void)
{
    uint8_t whoAmI = 0U;

    /*
     * 上电后等待内部电路稳定。
     * 传感器电源启动建议保留约 100 MS。
     */
    delay_MS(100U);

    /*
     * PWR_MGMT_1：
     * bit7 DEVICE_RESET = 1
     */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_PWR_MGMT_1,
        0x80U
    );

    delay_MS(100U);

    /*
     * 唤醒芯片，并选择陀螺仪 PLL 作为时钟源：
     * SLEEP = 0
     * CLKSEL = 001
     */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_PWR_MGMT_1,
        0x01U
    );

    delay_MS(10U);

    /*
     * 打开三轴加速度计和三轴陀螺仪。
     * 对应轴的待机位全部清零。
     */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_PWR_MGMT_2,
        0x00U
    );

    delay_MS(70U);

    /* 读取身份寄存器 */
    myI2C_ReadByte(
        ICM20608_ADDR,
        ICM20608_REG_WHO_AM_I,
        &whoAmI
    );

    if ((whoAmI != ICM20608_WHO_AM_I_VALUE) &&
        (whoAmI != ICM20608D_WHO_AM_I_VALUE)) {
        return false;
    }

    /*
     * 禁用 FIFO 和内部 I2C Master。
     * 当前使用 MSPM0 直接读取寄存器。
     */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_USER_CTRL,
        0x00U
    );

    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_FIFO_EN,
        0x00U
    );

    /*
     * 陀螺仪数字低通滤波。
     * DLPF_CFG = 3，带宽约 40～45 Hz。
     */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_CONFIG,
        0x03U
    );

    /*
     * 加速度计数字低通滤波。
     * A_DLPF_CFG = 3，带宽约 40～45 Hz。
     */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_ACCEL_CONFIG2,
        0x03U
    );

    /*
     * 采样率：
     *
     * sample_rate = 1000 / (1 + SMPLRT_DIV)
     *             = 1000 / (1 + 9)
     *             = 100 Hz
     */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_SMPLRT_DIV,
        9U
    );

    /*
     * 陀螺仪量程：
     * FS_SEL = 3，即 ±2000 °/s。
     *
     * bits[4:3] = 11
     */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_GYRO_CONFIG,
        0x18U
    );

    /*
     * 加速度计量程：
     * AFS_SEL = 2，即 ±8 g。
     *
     * bits[4:3] = 10
     */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_ACCEL_CONFIG,
        0x10U
    );

    /* 中断引脚使用默认配置 */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_INT_PIN_CFG,
        0x00U
    );

    /* 暂时不使用数据就绪中断 */
    myI2C_WriteByte(
        ICM20608_ADDR,
        ICM20608_REG_INT_ENABLE,
        0x00U
    );

    delay_MS(20U);

    return true;
}

/**
 * @brief 启动一次ICM20608原始寄存器异步读取。
 * @return 成功启动返回true，总线忙或上次数据未处理返回false。
 */
bool ICM20608_ReadStart(void)
{
    return I2c_read_start(
        ICM20608_ADDR,
        ICM20608_REG_ACCEL_XOUT_H,
        icm_read_buf,
        (uint16_t) sizeof(icm_read_buf)
    );                                              // 14字节由I2C中断状态机接收
}

/**
 * @brief 解析一帧已经由I2C中断接收完成的IMU原始数据。
 * @param data 原始数据输出地址。
 * @return 成功输出完整新数据返回true，数据未完成或参数无效返回false。
 */
bool ICM20608_ReadGet(ICM20608_RawData *data)
{
    if ((data == NULL) || (i2c_read_state != 3U)) {
        return false;
    }

    data->ax = (int16_t) (((uint16_t) icm_read_buf[0] << 8) |
                          icm_read_buf[1]);          // 加速度X轴高字节在前
    data->ay = (int16_t) (((uint16_t) icm_read_buf[2] << 8) |
                          icm_read_buf[3]);          // 加速度Y轴
    data->az = (int16_t) (((uint16_t) icm_read_buf[4] << 8) |
                          icm_read_buf[5]);          // 加速度Z轴
    data->temp = (int16_t) (((uint16_t) icm_read_buf[6] << 8) |
                            icm_read_buf[7]);        // 片内温度原始值
    data->gx = (int16_t) (((uint16_t) icm_read_buf[8] << 8) |
                          icm_read_buf[9]);          // 陀螺仪X轴
    data->gy = (int16_t) (((uint16_t) icm_read_buf[10] << 8) |
                          icm_read_buf[11]);         // 陀螺仪Y轴
    data->gz = (int16_t) (((uint16_t) icm_read_buf[12] << 8) |
                          icm_read_buf[13]);         // 陀螺仪Z轴

    i2c_read_state = 0U;                            // 数据已消费，允许下一个10 ms周期启动读取
    return true;
}
