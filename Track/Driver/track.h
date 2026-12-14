#ifndef TRACK_H
#define TRACK_H

#include <stdint.h>

#define TRACK_SENSOR_COUNT      (8U)
#define TRACK_THRESHOLD_DEFAULT_VALUES {701U, 324U, 262U, 270U, 274U, 308U, 607U, 956U}
#define TRACK_THRESHOLD_MAX     (4095U)

extern const uint16_t TRACK_DEFAULT_THRESHOLDS[TRACK_SENSOR_COUNT];
extern volatile uint16_t TRACK_THRESHOLD[TRACK_SENSOR_COUNT];
/** @brief 循迹位图：bit0～bit7对应s1～s8，s1最右、s8最左。 */
extern volatile uint8_t  track;
extern volatile uint16_t adc0[4];
extern volatile uint16_t adc1[4];

#endif
