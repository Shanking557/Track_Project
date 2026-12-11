#include "track.h"

#include "ti_msp_dl_config.h"

#include <stdbool.h>

volatile uint8_t track = 0U;

const uint16_t TRACK_DEFAULT_THRESHOLDS[TRACK_SENSOR_COUNT] = TRACK_THRESHOLD_DEFAULT_VALUES;
volatile uint16_t TRACK_THRESHOLD[TRACK_SENSOR_COUNT] = TRACK_THRESHOLD_DEFAULT_VALUES;

volatile uint16_t adc0[4] = {0U};
volatile uint16_t adc1[4] = {0U};

static uint16_t adc_history[8][8];
static uint32_t adc_sum[8];
static uint8_t adc_index[2];
static uint8_t adc_count[2];

/**
 * @brief 写入一个ADC样本并返回当前通道输出值。
 * @param channel 通道下标，0～7分别对应s1～s8。
 * @param slot 当前循环数组写入位置。
 * @param sample 本次原始采样值。
 * @param average true返回最近8次平均值，false返回本次采样值。
 * @return 当前通道对外输出值。
 */
static uint16_t Track_sample_update(uint8_t channel,
                                    uint8_t slot,
                                    uint16_t sample,
                                    bool average)
{
    adc_sum[channel] -= adc_history[channel][slot]; // 移除即将被覆盖的旧样本
    adc_history[channel][slot] = sample;            // 保存本次新样本
    adc_sum[channel] += sample;                     // 更新固定8点窗口滚动和

    if (average) {
        return (uint16_t) (adc_sum[channel] >> 3U); // 窗口长度为8，右移3位完成平均
    }

    return sample; // 前7次保持最快响应，直接输出最新采样
}

/**
 * @brief 根据通道输出值更新循迹位图中的一位。
 * @param bit track中的目标位。
 * @param adc 当前通道输出值。
 * @param channel 阈值数组中的通道下标。
 */
static void Track_bit_update(uint8_t bit, uint16_t adc, uint8_t channel)
{
    const uint8_t mask = (uint8_t) (1U << bit); // 生成当前循迹位掩码

    if (adc > TRACK_THRESHOLD[channel]) {
        track |= mask;                          // 高于阈值表示对应探头压线
    } else {
        track &= (uint8_t) ~mask;               // 低于阈值清除对应循迹位
    }
}

/**
 * @brief 读取ADC0四路结果并更新s1～s4循环平均输出。
 * @note MEM3中断产生时，本次sequence中的四路结果均已完成。
 */
void ADC12_0_INST_IRQHandler(void)
{
    switch (DL_ADC12_getPendingInterrupt(ADC12_0_INST))
    {
        case DL_ADC12_IIDX_MEM3_RESULT_LOADED:
        {
            const uint8_t slot = adc_index[0];             // s1～s4共用本组循环位置
            const uint8_t count = adc_count[0];            // 已完成的历史采样组数
            const bool average = count >= 7U;              // 第8次写入开始输出8点平均
            uint16_t sample[4];             // 保存本次四路原始结果
            uint8_t i;

            sample[0] = DL_ADC12_getMemResult(ADC12_0_INST, ADC12_0_ADCMEM_s1);
            sample[1] = DL_ADC12_getMemResult(ADC12_0_INST, ADC12_0_ADCMEM_s2);
            sample[2] = DL_ADC12_getMemResult(ADC12_0_INST, ADC12_0_ADCMEM_s3);
            sample[3] = DL_ADC12_getMemResult(ADC12_0_INST, ADC12_0_ADCMEM_s4);

            for (i = 0U; i < 4; i++) {
                adc0[i] = Track_sample_update(i, slot, sample[i], average);
            }

            adc_index[0] = (uint8_t) ((slot + 1U) & 7); // 环形移动到下一位置
            if (adc_count[0] < 8) {
                adc_count[0]++;                           // 计数达到8后保持饱和
            }

            Track_bit_update(0U, adc0[0], 0U);             // s1 最右
            Track_bit_update(1U, adc0[1], 1U);             // s2
            Track_bit_update(2U, adc0[2], 2U);             // s3
            Track_bit_update(3U, adc0[3], 3U);             // s4

            DL_ADC12_enableConversions(ADC12_0_INST);      // 允许下一次1 ms硬件事件触发

            break;
        }

        default:
            break;
    }
}

/**
 * @brief 读取ADC1四路结果并更新s5～s8循环平均输出。
 * @note MEM3中断产生时，本次sequence中的四路结果均已完成。
 */
void ADC12_1_INST_IRQHandler(void)
{
    switch (DL_ADC12_getPendingInterrupt(ADC12_1_INST))
    {
        case DL_ADC12_IIDX_MEM3_RESULT_LOADED:
        {
            const uint8_t slot = adc_index[1];             // s5～s8共用本组循环位置
            const uint8_t count = adc_count[1];            // 已完成的历史采样组数
            const bool average = count >= 7U;              // 第8次写入开始输出8点平均
            uint16_t sample[4];             // 保存本次四路原始结果
            uint8_t i;

            sample[0] = DL_ADC12_getMemResult(ADC12_1_INST, ADC12_1_ADCMEM_s5);
            sample[1] = DL_ADC12_getMemResult(ADC12_1_INST, ADC12_1_ADCMEM_s6);
            sample[2] = DL_ADC12_getMemResult(ADC12_1_INST, ADC12_1_ADCMEM_s7);
            sample[3] = DL_ADC12_getMemResult(ADC12_1_INST, ADC12_1_ADCMEM_s8);

            for (i = 0U; i < 4; i++) {
                adc1[i] = Track_sample_update(
                    (uint8_t) (i + 4),
                    slot,
                    sample[i],
                    average
                );
            }

            adc_index[1] = (uint8_t) ((slot + 1U) & 7); // 环形移动到下一位置
            if (adc_count[1] < 8) {
                adc_count[1]++;                           // 计数达到8后保持饱和
            }

            Track_bit_update(4U, adc1[0], 4U);             // s5
            Track_bit_update(5U, adc1[1], 5U);             // s6
            Track_bit_update(6U, adc1[2], 6U);             // s7
            Track_bit_update(7U, adc1[3], 7U);             // s8 最左

            DL_ADC12_enableConversions(ADC12_1_INST);      // 允许下一次1 ms硬件事件触发

            break;
        }

        default:
            break;
    }
}
