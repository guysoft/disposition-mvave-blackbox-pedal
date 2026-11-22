/* SPDX-License-Identifier: GPL-3.0-only */
#include "pedal_view.h"

#include <stdint.h>
static uint16_t pv_wire(uint16_t v) { return (uint16_t)((v << 8) | (v >> 8)); }
static void pv_pixel(uint16_t *px, int x, int y, uint16_t c) { if ((unsigned)x < 240u && (unsigned)y < 240u) px[y*240+x] = pv_wire(c); }
static void pv_rect(uint16_t *p, int x, int y, int w, int h, uint16_t c) { for (int r=y; r<y+h; r++) for (int cc=x; cc<x+w; cc++) pv_pixel(p, cc, r, c); }
static const char pv_chars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-./%+?";
static const uint8_t pv_letters[][7] = {
    {0,0,0,0,0,0,0}, {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
    {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31},
    {31,16,16,30,16,16,16}, {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17},
    {14,4,4,4,4,4,14}, {7,2,2,2,18,18,12}, {17,18,20,24,20,18,17},
    {16,16,16,16,16,16,31}, {17,27,21,21,17,17,17}, {17,25,25,21,19,19,17},
    {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13},
    {30,17,17,30,20,18,17}, {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
    {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4}, {17,17,17,21,21,27,17},
    {17,17,10,4,10,17,17}, {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14}, {0,0,0,31,0,0,0}, {0,0,0,0,0,12,12},
    {1,2,2,4,8,8,16}, {25,25,2,4,8,19,19}, {0,4,4,31,4,4,0}, {14,17,1,2,4,0,4},
};
static void pv_text(uint16_t *px, int x, int y, const char *t, int sc, uint16_t c) { for (; *t && x+5*sc<=240; t++, x+=6*sc) { uint32_t i=0; while (pv_chars[i] && pv_chars[i]!=*t) i++; if (!pv_chars[i]) i=sizeof(pv_chars)-2u; for (int r=0;r<7;r++) for (int cc=0;cc<5;cc++) if (pv_letters[i][r] & (1u<<(4-cc))) pv_rect(px, x+cc*sc, y+r*sc, sc, sc, c); } }

static uint16_t col_bg = 0x08a3, col_ink = 0xffff, col_mint = 0x9ff6, col_vio = 0xb69f,
                col_dim = 0x9cf3, col_amb = 0xfd20, col_red = 0xf800;

static const struct {
    uint32_t param;
    const char *label;
    int x, y;
} knobs[6] = {
    {DR_DELAY, "ECHO",  34,  38},
    {DR_MIX,   "MIX",  112,  38},
    {DR_SIZE,  "SIZE",  186, 38},
    {DR_REVERB,"VERB",  34,  98},
    {DR_CLOCK, "CLOCK",112,  98},
    {DR_SPRAY, "SPRAY", 186, 98},
};

static int param_norm_q10(uint32_t param, const dr_params *p)
{
    switch (param) {
    case DR_DELAY: return p->delay * 10 / 24576;
    case DR_MIX: return p->mix * 10 / 32767;
    case DR_SIZE: return (p->size_ms - 15) * 10 / 335;
    case DR_REVERB: return p->reverb * 10 / 24576;
    case DR_DELAY_TIME: return (p->delay_ms - DR_DELAY_MIN_MS) * 10 /
                              (DR_DELAY_MAX_MS - DR_DELAY_MIN_MS);
    case DR_DELAY_FEEDBACK: return p->feedback * 10 / 32768;
    case DR_SLIP_TIME: return (p->slip_ms - DR_SLIP_MIN_MS) * 10 /
                             (DR_SLIP_MAX_MS - DR_SLIP_MIN_MS);
    case DR_SLIP_PITCH: return (p->slip_pitch - DR_SLIP_MIN_PITCH) * 10 /
                              (DR_SLIP_MAX_PITCH - DR_SLIP_MIN_PITCH);
    case DR_CLOCK: return p->shared_clock || p->loop_mode == DR_LOOP_TAPE ? p->tape_clock :
                          p->clock_milli == 500 ? 0 : p->clock_milli == 2000 ? 10 : 5;
    case DR_TAPE_LENGTH: return p->tape_length / 10;
    case DR_TAPE_SPEED: return p->tape_speed * 10 / (DR_TAPE_SPEEDS - 1);
    case DR_SPRAY: return p->spray_ms * 10 / 500;
    default: return 5;
    }
}

int pv_knob_for_param(uint32_t param)
{
    for (int i = 0; i < 6; i++) if (knobs[i].param == param) return i;
    return -1;
}

static void draw_knob(uint16_t *px, int cx, int cy, int norm10, int selected)
{
    int r = 18;
    uint16_t body = selected ? 0x6b4d : 0x31ac;
    uint16_t col = selected ? col_mint : col_amb;
    if (selected) {
        for (int dy = -r-3; dy <= r+3; dy++)
            for (int dx = -r-3; dx <= r+3; dx++) {
                int d2 = dx*dx + dy*dy;
                if (d2 >= (r+1)*(r+1) && d2 <= (r+3)*(r+3)) pv_pixel(px, cx+dx, cy+dy, col_mint);
            }
    }
    /* Body */
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
            if (dx*dx + dy*dy <= r*r) pv_pixel(px, cx+dx, cy+dy, body);
    for (int dy = -r; dy <= r; dy++)
        for (int dx = -r; dx <= r; dx++)
            if (dx*dx + dy*dy == r*r+1 || dx*dx + dy*dy == r*r+2) pv_pixel(px, cx+dx, cy+dy, selected ? col_mint : col_dim);
    /* Outline */
    for (int a = 0; a < 64; a++) {
        int ang = a * 360 / 64;
        int x = cx + (r * (ang < 90 || ang > 270 ? 1 : -1) * (ang % 90 < 45 ? 10 : 7) / 10);
        (void)x;
    }
    /* Ring arc for value: 270deg sweep from -135 to +135 */
    for (int step = 0; step <= norm10; step++) {
        int ang = -135 + step * 270 / 10;
        int rx = cx + (r+3) * (ang > -90 && ang < 90 ? 1 : -1) * 6 / 10;
        int ry = cy + (r+3) * (ang > 0 ? 1 : -1) * 6 / 10;
        /* approximate: just a small tick along outer ring */
        pv_pixel(px, rx, ry, col);
        pv_pixel(px, rx+1, ry, col);
    }
    /* Pointer: map norm 0..10 to angle -135..+135 */
    int ang = -135 + norm10 * 27;
    int px2 = cx + (r-4) * (ang > -45 && ang < 135 ? 1 : -1) * 7 / 10;
    int py2 = cy + (r-4) * (ang > 0 && ang < 180 ? 1 : -1) * 7 / 10;
    /* Use simple cardinal approximation without float: pick nearest cardinal from norm */
    (void)px2; (void)py2;
    /* Draw pointer as short line from center; use integer direction from norm bucket */
    static const int8_t dxs[11] = {-10,-9,-7,-3,0,0,0,3,7,9,10};
    static const int8_t dys[11] = {-6,-10,-12,-13,-11,-6,6,10,12,10,6};
    int idx = norm10 < 0 ? 0 : norm10 > 10 ? 10 : norm10;
    pv_rect(px, cx, cy, 2, 2, col_ink);
    for (int t = 0; t < 12; t++) {
        int x = cx + dxs[idx] * t / 11;
        int y = cy + dys[idx] * t / 11;
        pv_rect(px, x, y, 2, 2, col_ink);
    }
}

void pv_draw(uint16_t *pixels, const ds_view *view, uint32_t selected)
{
    uint32_t wet = view->params.wet_mode;
    int alternate = wet != DR_WET_BASELINE;
    int tape = view->params.loop_mode == DR_LOOP_TAPE;
    for (uint32_t i = 0; i < 240u*240u; i++) pixels[i] = pv_wire(col_bg);
    pv_text(pixels, 8, 8, "DISPOSITION", 1, col_mint);
    pv_text(pixels, 164, 8, "PEDAL", 1, col_vio);
    pv_rect(pixels, 8, 18, 224, 1, col_dim);

    for (int i = 0; i < 6; i++) {
        int sel = (int)knobs[i].param == (int)selected;
        uint32_t param = dc_parameter(&view->params, knobs[i].param);
        int norm = param_norm_q10(param, &view->params);
        const char *caption = alternate && knobs[i].param == DR_DELAY ? "TIME" :
                              alternate && knobs[i].param == DR_REVERB ? "MODIFY" :
                              param == DR_TAPE_LENGTH ? "LENGTH" :
                              param == DR_TAPE_SPEED ? "SPEED" : knobs[i].label;
        draw_knob(pixels, knobs[i].x, knobs[i].y, norm, sel);
        int width = 0;
        for (const char *label = caption; *label; label++) width += 6;
        pv_text(pixels, knobs[i].x - width / 2, knobs[i].y + 24, caption, 1, sel ? col_mint : col_ink);
        if (sel) pv_rect(pixels, knobs[i].x - 22, knobs[i].y - 23, 44, 2, col_mint);
    }

    pv_text(pixels, 12, 130, wet == DR_WET_SLIP ? "SLIP MODE" :
                            wet == DR_WET_DELAY ? "DELAY MODE" : "DELAY + REVERB", 1, col_vio);
    char val[24];
    if (tape || view->params.shared_clock) {
        dc_tape_window(val, DR_CAPACITY, view->params.tape_clock);
        pv_text(pixels, 146, 130, tape ?
                (view->params.frozen ? "TAPE HOLD" : view->tape_fresh < DR_CAPACITY ? "TAPE FILL" : "TAPE MAX") :
                (view->params.frozen ? "GRAIN HOLD" : view->tape_fresh < DR_CAPACITY ? "GRAIN FILL" : "GRAIN MAX"),
                1, col_vio);
        if (!view->params.frozen) pv_text(pixels, 200, 130, val, 1, col_dim);
    } else pv_text(pixels, 146, 130, "GRAIN CAPTURE", 1, col_vio);
    pv_rect(pixels, 8, 140, 224, 1, col_dim);
    pv_rect(pixels, 8, 142, 224, 40, col_bg);
    pv_rect(pixels, 8, 182, 224, 1, col_dim);

    selected = dc_parameter(&view->params, selected);
    dc_value(val, &view->params, selected);
    pv_text(pixels, 8, 148, dc_name(selected), 1, col_vio);
    pv_text(pixels, 84, 146, val, 2, col_ink);
    if (view->params.bypass || view->params.frozen) pv_text(pixels, 8, 166, dc_help(selected), 1, col_dim);
    else pv_text(pixels, 8, 166, dc_help(selected), 1, col_ink);

    const char *left = view->params.bypass ? "BYPASS" : "ACTIVE";
    const char *right = view->params.frozen ? "HOLD" : "CAPTURE";
    pv_text(pixels, 12, 192, left, 1, view->params.bypass ? col_red : col_mint);
    pv_text(pixels, 156, 192, right, 1, view->params.frozen ? col_mint : col_amb);
    pv_text(pixels, 6, 208, alternate ? "FX TIME   AMP MIX" : "FX ECHO   AMP MIX", 1, col_ink);
    pv_text(pixels, 126, 208, tape ? "MOD LENGTH" : "MOD SIZE", 1, col_ink);
    pv_text(pixels, 6, 220, alternate ? "DLY MODIFY  REV CLOCK" : "DLY VERB    REV CLOCK", 1, col_ink);
    pv_text(pixels, 146, 220, tape ? "CAB SPEED" : "CAB SPRAY", 1, col_ink);

    if (view->input_peak >= 0x7f0000u) pv_text(pixels, 10, 22, "CLIP", 1, col_red);
    else if (view->rejected) pv_text(pixels, 10, 22, "LIMIT", 1, col_amb);
    if (view->fault || view->late || view->lcd_timeouts)
        pv_text(pixels, 70, 22, view->fault ? "MUTED" : "CHECK", 1, col_red);
}

static const char *const pv_wet_names[DR_WET_MODES] = {"BASELINE", "DELAY", "SLIP"};

static void pv_switches(uint16_t *pixels, const dc_state *panel, int passthrough)
{
    uint32_t selected = panel->switch_row;
    uint32_t mode = panel->params.wet_mode;
    static const struct { const char *name, *positions, *note; } rows[DC_SWITCH_ROWS] = {
        {"WET MODE", "BASELINE / DELAY / SLIP", "REVERB UNAVAILABLE"},
        {"ROUTING", "IN / IN+LOOP / LOOP", "NEEDS SEPARATE SIGNAL PATHS"},
        {"LOOP MODE", "GRAINS / TAPE", "SWITCHING STARTS NEW CAPTURE"},
        {"PRESETS", "LEFT / LIVE / RIGHT", "LIVE ONLY. SLOTS UNAVAILABLE"},
        {"CLOCK MODE", "SHARED / LEGACY", "SWITCHING STARTS NEW CAPTURE"},
    };
    for (uint32_t i = 0; i < DC_SWITCH_ROWS; i++) {
        int y = 29 + (int)i * 30;
        if (i == selected) {
            pv_rect(pixels, 8, y - 4, 224, 30, 0x2129);
            pv_rect(pixels, 8, y - 4, 2, 30, col_mint);
        }
        pv_text(pixels, 15, y, rows[i].name, 1, i == selected ? col_mint : col_ink);
        int wet = i == DC_WET_ROW && !passthrough;
        int loop = i == DC_LOOP_ROW && !passthrough;
        int clock = i == DC_CLOCK_ROW && !passthrough;
        pv_text(pixels, 15, y + 13, rows[i].positions, 1, col_dim);
        const char *active = pv_wet_names[mode < DR_WET_MODES ? mode : DR_WET_BASELINE];
        pv_text(pixels, i == 3 ? 202 : 160, y, wet ? active : loop ?
                (panel->params.loop_mode == DR_LOOP_TAPE ? "TAPE" : "GRAINS") :
                clock ? (panel->params.shared_clock ? "SHARED" : "LEGACY") :
                i == 3 ? "LIVE" : "UNAVAILABLE", 1, wet || loop || clock || i == 3 ? col_mint : col_amb);
        if (i == selected) pv_text(pixels, 8, 184,
                (i == DC_WET_ROW || i == DC_LOOP_ROW || i == DC_CLOCK_ROW) && passthrough ?
                "UNAVAILABLE IN PASSTHROUGH" : (loop || clock) && panel->params.frozen ?
                "RELEASE CAPTURE TO CHANGE" : loop && panel->params.shared_clock ?
                "SHARED CLOCK KEEPS CAPTURE" : rows[i].note, 1, col_ink);
    }
}

static void pv_dips(uint16_t *pixels, uint32_t selected)
{
    static const struct { const char *name, *note; } rows[DC_DIP_ROWS] = {
        {"TIME", "AUTOMATE WET TIME"},
        {"MOD WET", "AUTOMATE WET MODIFY"},
        {"CLOCK", "AUTOMATE CLOCK"},
        {"MOD LOOP", "AUTOMATE LOOP MODIFY"},
        {"LENGTH", "AUTOMATE LOOP LENGTH"},
        {"BOUNCE", "CONTINUOUS OR ONE-SHOT RAMP"},
        {"SWEEP", "RANGE TOWARD BOTTOM OR TOP"},
        {"POLARITY", "NORMAL OR REVERSE EXP/CV"},
        {"CLASSIC", "LEGACY SOUND AND RESPONSE"},
        {"MISO", "MONO IN / STEREO OUT"},
        {"SPREAD", "MODE-SPECIFIC STEREO"},
        {"DRY KILL", "REMOVE DRY EVEN IN BYPASS"},
        {"TRAILS", "WET TAILS AFTER BYPASS"},
        {"LATCH", "LATCH FOOTSWITCH HOLD ACTIONS"},
        {"NO DUB", "ZERO LOOP OVERDUB FEEDBACK"},
        {"SMOOTH", "CONTINUOUS CLOCK ADJUSTMENT"},
    };
    pv_text(pixels, 8, 29, "CONTROL", 1, col_vio);
    pv_text(pixels, 124, 29, "CUSTOMIZE", 1, col_vio);
    for (uint32_t i = 0; i < DC_DIP_ROWS; i++) {
        int x = i < DC_DIP_BANK_SIZE ? 8 : 124;
        int y = 48 + (int)(i % DC_DIP_BANK_SIZE) * 15;
        if (i == selected) {
            pv_rect(pixels, x, y - 3, 108, 13, 0x2129);
            pv_rect(pixels, x, y - 3, 2, 13, col_mint);
        }
        pv_text(pixels, x + 6, y, rows[i].name, 1, i == selected ? col_mint : col_ink);
        pv_text(pixels, x + 89, y, "--", 1, col_amb);
        if (i == selected) pv_text(pixels, 8, 184, rows[i].note, 1, col_ink);
    }
    pv_text(pixels, 8, 170, "-- UNAVAILABLE", 1, col_amb);
}

static void pv_picker(uint16_t *pixels, const dc_state *panel)
{
    static const char *const loop_names[] = {"GRAINS", "TAPE"};
    static const char *const clock_names[] = {"SHARED", "LEGACY"};
    int loop = panel->loop_picker;
    int clock = panel->clock_picker;
    const char *const *names = clock ? clock_names : loop ? loop_names : pv_wet_names;
    uint32_t count = clock ? 2 : loop ? DR_LOOP_MODES : DR_WET_MODES;
    uint32_t choice = clock ? panel->clock_choice : loop ? panel->loop_choice : panel->wet_choice;
    uint32_t active = clock ? !panel->params.shared_clock :
                      loop ? panel->params.loop_mode : panel->params.wet_mode;
    pv_text(pixels, 8, 32, clock ? "SELECT CLOCK MODE" : loop ? "SELECT LOOP MODE" : "SELECT WET MODE", 2, col_ink);
    for (uint32_t mode = 0; mode < count; mode++) {
        int y = 65 + (int)mode * 36;
        int selected = mode == choice;
        if (selected) {
            pv_rect(pixels, 8, y - 5, 224, 25, 0x2129);
            pv_rect(pixels, 8, y - 5, 2, 25, col_mint);
        }
        pv_text(pixels, 16, y, names[mode], 2,
                selected ? col_mint : col_ink);
        if (mode == active)
            pv_text(pixels, 184, y + 3, "ACTIVE", 1, col_dim);
    }
    pv_text(pixels, 8, 176, clock ? "SWITCHING STARTS NEW CAPTURE" :
            loop ? "ENV AND STRETCH UNAVAILABLE" : "REVERB UNAVAILABLE", 1, col_amb);
}

void pv_draw_panel(uint16_t *pixels, const ds_view *view, const dc_state *panel, int passthrough)
{
    if (panel->view == DC_PEDAL_VIEW) {
        pv_draw(pixels, view, panel->selected);
    } else if (panel->view == DC_SWITCHES_VIEW || panel->view == DC_DIPS_VIEW) {
        int dips = panel->view == DC_DIPS_VIEW;
        int picker = panel->wet_picker || panel->loop_picker || panel->clock_picker;
        int editable = !dips && !passthrough && (panel->switch_row == DC_WET_ROW ||
                       ((panel->switch_row == DC_LOOP_ROW || panel->switch_row == DC_CLOCK_ROW) &&
                        !panel->params.frozen));
        for (uint32_t i = 0; i < 240u*240u; i++) pixels[i] = pv_wire(col_bg);
        pv_text(pixels, 8, 8, "DISPOSITION", 1, col_mint);
        pv_text(pixels, 164, 8, dips ? "DIP SWITCHES" : "SWITCHES", 1, col_vio);
        pv_rect(pixels, 8, 18, 224, 1, col_dim);
        if (picker) pv_picker(pixels, panel);
        else if (dips) pv_dips(pixels, panel->dip_row);
        else pv_switches(pixels, panel, passthrough);
        pv_rect(pixels, 8, 198, 224, 1, col_dim);
        pv_text(pixels, 8, 206, picker ? "PARA TURN CHOOSE / PRESS APPLY" :
                editable ?
                "PARA TURN MOVE / PRESS SELECT" : "PARA TURN MOVE / READ ONLY", 1, col_dim);
        pv_text(pixels, 8, 222, picker ? "HOME CANCEL" :
                dips ? "HOME ADVANCED" : "HOME DIP SWITCHES", 1, col_mint);
        const char *status = view->fault ? "MUTED" :
                             view->late || view->lcd_timeouts ? "CHECK" :
                             view->params.bypass ? "BYPASS" :
                             view->params.frozen ? "HOLD" : "CAPTURE";
        pv_text(pixels, 184, 222, status, 1, view->fault || view->late || view->lcd_timeouts ?
                col_red : col_amb);
    } else {
        ds_draw(pixels, view, panel->selected, passthrough);
    }
}
