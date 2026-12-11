#include "Fusion_app.h"
#include "FusionAhrs.h"
#include "FusionBias.h"
#include <stddef.h>

//#define ICM20608_GYRO_SCALE         16.4f
//#define ICM20608_ACCEL_SCALE        4096.0f
//#define ICM20608_SAMPLE_RATE_HZ     100.0f

#define ICM20608_GYRO_DPS_PER_LSB    0.0609756098f
#define ICM20608_ACCEL_G_PER_LSB     0.000244140625f
#define ICM20608_SAMPLE_RATE_HZ      100.0f

static FusionAhrs fusion_ahrs;
static FusionBias fusion_bias;

/**
 * @brief 从AHRS四元数计算航向角。
 * @return 航向角，单位为度。
 */
static float Fusion_yaw(void)
{
    const FusionQuaternion q = FusionAhrsGetQuaternion(&fusion_ahrs);

    const float numerator =
        q.element.x * q.element.y +
        q.element.w * q.element.z;

    const float denominator =
        q.element.w * q.element.w +
        q.element.x * q.element.x -
        0.5f;

    return atan2f(numerator, denominator) * 57.2957795f;
}

void Fusion_Init(void)
{
    FusionAhrsInitialise(&fusion_ahrs);

    FusionAhrsSettings settings = fusionAhrsDefaultSettings;

    settings.sampleRate            = 100.0f;
    settings.convention            = FusionConventionNwu;
    settings.gain                  = 0.5f;
    settings.gyroscopeRange        = 2000.0f;
    settings.accelerationRejection = 10.0f;
    settings.recoveryTriggerPeriod = 500U;

    FusionAhrsSetSettings(&fusion_ahrs, &settings);

    FusionBiasInitialise(&fusion_bias);

    FusionBiasSettings bias_settings = fusionBiasDefaultSettings;

    bias_settings.sampleRate          = 100.0f;
    bias_settings.stationaryThreshold = 3.0f;
    bias_settings.stationaryPeriod    = 3.0f;

    FusionBiasSetSettings(&fusion_bias, &bias_settings);
}

float Fusion_Update(const ICM20608_RawData *raw)
{
    if (raw == NULL) {
        return 0.0f;
    }

    FusionVector gyroscope = {
        .axis = {
            .x = (float)raw->gx * ICM20608_GYRO_DPS_PER_LSB,
            .y = (float)raw->gy * ICM20608_GYRO_DPS_PER_LSB,
            .z = (float)raw->gz * ICM20608_GYRO_DPS_PER_LSB,
        }
    };

    FusionVector accelerometer = {
        .axis = {
            .x = (float)raw->ax * ICM20608_ACCEL_G_PER_LSB,
            .y = (float)raw->ay * ICM20608_ACCEL_G_PER_LSB,
            .z = (float)raw->az * ICM20608_ACCEL_G_PER_LSB,
        }
    };

    gyroscope = FusionBiasUpdate(
        &fusion_bias,
        gyroscope
    );

    FusionAhrsUpdateNoMagnetometer(
        &fusion_ahrs,
        gyroscope,
        accelerometer
    );

    return Fusion_yaw();
}