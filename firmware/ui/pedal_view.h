/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_PEDAL_VIEW_H
#define DISPOSITION_PEDAL_VIEW_H
#include "screen.h"
/* Original pedal-inspired surface. No third-party names, logotypes or
 * artwork are copied. 240x240, six knob positions + mode/footswitch hints.
 * Highlights the knob that corresponds to the currently selected parameter. */
void pv_draw(uint16_t *pixels, const ds_view *view, uint32_t selected);
/* Panel navigation is main-loop state, not part of the audio snapshot. */
void pv_draw_panel(uint16_t *pixels, const ds_view *view, const dc_state *panel, int passthrough);
int pv_knob_for_param(uint32_t param);
#endif
