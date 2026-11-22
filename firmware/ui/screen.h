/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_SCREEN_H
#define DISPOSITION_SCREEN_H
#include "../pedal/controls.h"
typedef struct {
    dr_params params;
    dr_grain grains[DR_GRAINS];
    uint16_t peaks[DR_WAVE];
    uint32_t valid, write, source, rejected;
    uint32_t tape_fresh;
    uint8_t tape_capture_clock, tape_mixed;
    uint32_t blocks, max_us, late, fault, input_peak, output_peak, lcd_timeouts;
} ds_view;
/* RGB565 framebuffer in LCD wire byte order. Caller owns 240*240 pixels. */
void ds_draw(uint16_t *pixels, const ds_view *view, uint32_t selected, int passthrough);
void ds_snapshot(ds_view *view, const dr_engine *engine);
#endif
