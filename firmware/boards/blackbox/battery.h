/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_BLACKBOX_BATTERY_H
#define DISPOSITION_BLACKBOX_BATTERY_H
#include <stdint.h>

/* PC9 senses half the pack voltage. 3.3 V ADC reference is nominal. */
static inline unsigned db_battery_percent(uint32_t *filtered, int32_t raw)
{
    static const uint16_t levels[] = {3300, 3550, 3680, 3750, 3820, 3900, 3990, 4070, 4150};
    if (raw < 0 || raw > 1023) return 0;
    uint32_t mv = ((uint32_t)raw * 6600u + 511u) / 1023u;
    if (mv < 2500u || mv > 4500u) return 0;
    /* Keep fractional millivolts so the low-pass does not stick below a threshold. */
    uint32_t sample = mv * 4u;
    *filtered = *filtered ? (3u * *filtered + sample + 2u) / 4u : sample;
    mv = (*filtered + 2u) / 4u;
    if (mv <= levels[0]) return 1;
    for (unsigned i = 0; i < 8; i++) {
        if (mv < levels[i + 1]) {
            uint32_t span = levels[i + 1] - levels[i];
            return 1u + (100u * (i * span + mv - levels[i]) + 4u * span) / (8u * span);
        }
    }
    return 101;
}
#endif
