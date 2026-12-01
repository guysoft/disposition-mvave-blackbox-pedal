/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_REVERB_SHIFT_H
#define DISPOSITION_REVERB_SHIFT_H
#include <stdint.h>

typedef struct {
    int32_t x[2][4][2], y[2][4][2], quadrature_delay;
    uint32_t phase, parity;
} dr_reverb_shift;

static inline int32_t dr_shift_sine(uint32_t phase)
{
    static const uint16_t quarter[] = {
        0, 3212, 6393, 9512, 12540, 15447, 18205, 20788, 23170,
        25330, 27246, 28899, 30274, 31357, 32138, 32610, 32768,
    };
    uint32_t p = (phase >> 16) & 16383u;
    if (phase & 0x40000000u) p = 16384u - p;
    uint32_t i = p >> 10;
    int32_t s = quarter[i];
    if (i < 16u) s += (quarter[i + 1u] - s) * (int32_t)(p & 1023u) / 1024;
    return phase & 0x80000000u ? -s : s;
}

/* Quadrature pair from Olli Niemitalo's published allpass design:
 * https://web.archive.org/web/20120312111546/http://yehar.com/blog?p=368
 * Coefficients are a^2 in Q15. Each section uses two-sample histories. */
static inline int32_t dr_shift_up(dr_reverb_shift *s, int32_t sample, uint32_t step)
{
    static const int32_t a[2][4] = {
        {5301, 24020, 30977, 32460}, {15709, 28712, 32001, 32686},
    };
    int32_t out[2];
    for (uint32_t k = 0; k < 2u; k++) {
        int32_t x = sample * 16; /* fractional state avoids PCM16 dead zones */
        for (uint32_t j = 0; j < 4u; j++) {
            int32_t *old_x = &s->x[k][j][s->parity];
            int32_t *old_y = &s->y[k][j][s->parity];
            int32_t sum = x + *old_y;
            int32_t y = sum / 32768 * a[k][j] +
                        sum % 32768 * a[k][j] / 32768 - *old_x;
            *old_x = x;
            x = *old_y = y < -2097152 ? -2097152 : y > 2097152 ? 2097152 : y;
        }
        out[k] = x;
    }
    int32_t q = s->quadrature_delay;
    s->quadrature_delay = out[1];
    s->parity ^= 1u;
    uint32_t phase = s->phase;
    s->phase += step;
    return (out[0] / 64 * dr_shift_sine(phase + 0x40000000u) / 8192) -
           (q / 64 * dr_shift_sine(phase) / 8192);
}
#endif
