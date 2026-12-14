#ifndef TRACK_CALIBRATION_H
#define TRACK_CALIBRATION_H
#include <stdint.h>

/* 100 Hz. Status AA C1 state seconds failed_mask CRC8, alongside AA 03. */
enum { CAL_IDLE, CAL_WHITE, CAL_SWEEP, CAL_SAVED, CAL_RETRY, CAL_FLASH };
enum { WHITE_TICKS = 200, SWEEP_TICKS = 800, RESULT_TICKS = 400 };
typedef struct {
    uint8_t state, failed;
    uint16_t ticks;
    uint16_t low[8], white[8], peak[8], block[8], threshold[8];
} Calibration;

static void cal_begin(Calibration *c)
{
    *c = (Calibration){0};
    c->state = CAL_WHITE;
    for (unsigned i=0; i<8; ++i) c->low[i] = 4095;
}

/* Return 1 once, only when all channels have a usable span. */
static int cal_step(Calibration *c, const uint16_t adc[8])
{
    if (!c->state) return 0;
    ++c->ticks;
    if (c->state == CAL_WHITE) {
        if (c->ticks > 30) {
            for (unsigned i=0; i<8; ++i) {
                if (adc[i] < c->low[i]) c->low[i] = adc[i];
                if (adc[i] > c->white[i]) c->white[i] = adc[i];
            }
        }
        if (c->ticks == WHITE_TICKS) {
            for (unsigned i=0; i<8; ++i)
                if (!c->low[i] || c->white[i]-c->low[i] > 20)
                    c->failed |= 1U << i;
            c->state = c->failed ? CAL_RETRY : CAL_SWEEP;
            c->ticks = 0;
        }
    } else if (c->state == CAL_SWEEP) {
        for (unsigned i=0; i<8; ++i) {
            /* Peak of 50 ms block minima rejects short spikes. */
            if (c->ticks % 5 == 1 || adc[i] < c->block[i]) c->block[i] = adc[i];
            if (c->ticks % 5 == 0 && c->block[i] > c->peak[i]) c->peak[i] = c->block[i];
        }
        if (c->ticks == SWEEP_TICKS) {
            for (unsigned i=0; i<8; ++i) {
                int span = (int)c->peak[i] - c->white[i];
                int noise = c->white[i] - c->low[i];
                if (span < 30 || span < 3*noise) {
                    c->failed |= 1U << i;
                    continue;
                }
                /* Prefer the white side for partial coverage of a narrow line. */
                int margin = (span*35+50)/100;
                if (margin > 100) margin = 100;
                c->threshold[i] = (uint16_t)(c->white[i]+margin);
            }
            c->ticks = 0;
            c->state = c->failed ? CAL_RETRY : CAL_SAVED;
            return !c->failed;
        }
    } else if (c->ticks >= RESULT_TICKS) {
        c->state = CAL_IDLE;
    }
    return 0;
}
#endif
