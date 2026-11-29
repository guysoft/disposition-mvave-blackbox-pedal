/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_SCREEN_H
#define DISPOSITION_SCREEN_H
#include "../pedal/controls.h"
typedef struct {
    dr_params params;
    dr_grain grains[DR_GRAINS];
    uint16_t peaks[DR_WAVE];
    uint32_t valid, write, source, rejected;
    uint32_t tape_fresh, loop_cycles;
    uint8_t tape_capture_clock, tape_mixed, loop_pulse;
    uint8_t battery, battery_usb; /* 0 unknown, 1..101 encode 0..100%; USB host, not charger state. */
    uint32_t blocks, max_us, late, fault, input_peak, output_peak, lcd_timeouts;
} ds_view;
enum { DS_LED_WET = 1u, DS_LED_LOOP = 2u };
static inline unsigned ds_status_leds(const dr_params *params, int enabled, int loop_pulse)
{
    if (!enabled || params->bypass) return 0;
    return (params->wet_off ? 0u : DS_LED_WET) |
           (params->frozen || loop_pulse ? DS_LED_LOOP : 0u);
}
/* RGB565 framebuffer in LCD wire byte order. Caller owns 240*240 pixels. */
void ds_draw(uint16_t *pixels, const ds_view *view, uint32_t selected, int passthrough);
void ds_snapshot(ds_view *view, const dr_engine *engine);
#endif
