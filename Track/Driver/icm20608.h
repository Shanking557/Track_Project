#ifndef __ICM20608_H
#define __ICM20608_H

#include <stdint.h>
#include <stdbool.h>

/* AD0 接地通常为 0x68，接高电平通常为 0x69 */
#define ICM20608_ADDR               0x68U

#define ICM20608_REG_SMPLRT_DIV     0x19U
#define ICM20608_REG_CONFIG         0x1AU
#define ICM20608_REG_GYRO_CONFIG    0x1BU
#define ICM20608_REG_ACCEL_CONFIG   0x1CU
#define ICM20608_REG_ACCEL_CONFIG2  0x1DU

#define ICM20608_REG_FIFO_EN        0x23U
#define ICM20608_REG_INT_PIN_CFG    0x37U
#define ICM20608_REG_INT_ENABLE     0x38U
#define ICM20608_REG_INT_STATUS     0x3AU

#define ICM20608_REG_ACCEL_XOUT_H   0x3BU
#define ICM20608_REG_TEMP_OUT_H     0x41U
#define ICM20608_REG_GYRO_XOUT_H    0x43U

#define ICM20608_REG_USER_CTRL      0x6AU
#define ICM20608_REG_PWR_MGMT_1     0x6BU
#define ICM20608_REG_PWR_MGMT_2     0x6CU
#define ICM20608_REG_WHO_AM_I       0x75U

#define ICM20608_WHO_AM_I_VALUE     0xAFU
#define ICM20608D_WHO_AM_I_VALUE    0xAEU

typedef struct {
    int16_t ax;
    int16_t ay;
    int16_t az;

    int16_t temp;

    int16_t gx;
    int16_t gy;
    int16_t gz;
} ICM20608_RawData;

bool ICM20608_Init(void);
bool ICM20608_ReadStart(void);
bool ICM20608_ReadGet(ICM20608_RawData *data);

#endif
