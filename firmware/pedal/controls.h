/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DISPOSITION_CONTROLS_H
#define DISPOSITION_CONTROLS_H
#include "../dsp/realtime.h"
enum { DC_HOME, DC_FX, DC_AMP, DC_MOD, DC_DLY, DC_REV, DC_CAB,
       DC_LEFT, DC_RIGHT, DC_PUSH, DC_KEYS };
enum { DC_VIRTUAL_DUB = 1u << DC_KEYS, DC_TAP_MAX = 200, DC_DUB_HOLD = 450, DC_WET_HOLD = 450 };
enum { DC_CONFIRM_MS = 3000 };
enum { DC_ADVANCED_VIEW, DC_PEDAL_VIEW, DC_SWITCHES_VIEW, DC_DIPS_VIEW, DC_VIEWS };
enum { DC_SWITCH_ROWS = 4 };
enum { DC_WET_ROW = 0, DC_ROUTE_ROW = 1, DC_LOOP_ROW = 2 };
enum { DC_DIP_LATCH, DC_DIP_MISO, DC_DIP_SPREAD, DC_DIP_ROWS };
enum { DC_PANEL_KNOBS = 6, DC_PANEL_WET = DC_PANEL_KNOBS, DC_PANEL_ROUTE, DC_PANEL_LOOP, DC_PANEL_ITEMS, DC_PANEL_HOLD = 450 };
typedef struct {
    dr_params params;
    uint16_t stable, candidate;
    uint8_t debounce[DC_KEYS], selected;
    uint8_t view, switch_row, dip_row, passthrough;
    uint8_t wet_picker, wet_choice;
    uint8_t route_picker, route_choice;
    uint8_t loop_picker, loop_choice;
    uint8_t panel_switch; /* Zero when a knob is focused. */
    uint8_t latch, overdub_latched, loop_layered;
    uint16_t panel_hold, left_hold, right_hold, confirm_ms;
} dc_state;
extern const uint8_t dc_panel_knobs[DC_PANEL_KNOBS];
void dc_init(dc_state *state, dr_params params);
uint32_t dc_wet_index(uint32_t mode);
uint32_t dc_loop_index(uint32_t mode);
int dc_tick(dc_state *state, uint16_t raw, int32_t encoder);
void dc_set_wet_mode(dc_state *state, uint32_t mode);
uint32_t dc_parameter(const dr_params *params, uint32_t slot);
const char *dc_name(uint32_t parameter);
const char *dc_help(const dr_params *params, uint32_t parameter);
void dc_value(char out[24], const dr_params *params, uint32_t parameter);
void dc_tape_window(char out[24], uint32_t samples, uint32_t clock);
void dc_tape_ratio(char out[24], uint32_t clock, uint32_t captured);
#endif
