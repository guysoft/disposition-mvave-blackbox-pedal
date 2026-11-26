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
    {DR_DELAY, "ECHO",   47,  58},
    {DR_MIX,   "MIX",   120,  58},
    {DR_SIZE,  "SIZE",  193,  58},
    {DR_REVERB,"VERB",   47, 107},
    {DR_CLOCK, "CLOCK", 120, 107},
    {DR_SPRAY, "SPRAY", 193, 107},
};

/* Representative positions within the published stepped bands. Anchor
 * endpoints and center explicitly; these are display positions, not MIDI input. */
static const uint8_t pv_clock_positions[] = {0, 11, 23, 35, 47, 64, 77, 90, 103, 116, 128};
static const uint8_t pv_tape_positions[] = {0, 14, 33, 52, 64, 91, 109, 128};

int pv_dial_position(uint32_t param, const dr_params *p)
{
    switch (param) {
    case DR_DELAY: return p->delay * 128 / 24576;
    case DR_MIX: return p->mix * 128 / 32767;
    case DR_SIZE: return (p->size_ms - 15) * 128 / 335;
    case DR_REVERB: return p->reverb * 128 / 24576;
    case DR_DELAY_TIME: return (p->delay_ms - DR_DELAY_MIN_MS) * 128 /
                              (DR_DELAY_MAX_MS - DR_DELAY_MIN_MS);
    case DR_DELAY_FEEDBACK: return p->feedback * 128 / 32768;
    case DR_SLIP_TIME: return (p->slip_ms - DR_SLIP_MIN_MS) * 128 /
                             (DR_SLIP_MAX_MS - DR_SLIP_MIN_MS);
    case DR_SLIP_PITCH: return (p->slip_pitch - DR_SLIP_MIN_PITCH) * 128 /
                              (DR_SLIP_MAX_PITCH - DR_SLIP_MIN_PITCH);
    case DR_CLOCK:
        if (p->shared_clock || p->loop_mode == DR_LOOP_TAPE)
            return pv_clock_positions[p->tape_clock < DR_TAPE_CLOCKS ? p->tape_clock : DR_TAPE_CLOCK_DEFAULT];
        return p->clock_milli == 500 ? 0 : p->clock_milli == 2000 ? 128 : 64;
    case DR_TAPE_LENGTH: return (p->tape_length - 1) * 128 / 99;
    case DR_TAPE_SPEED: return pv_tape_positions[p->tape_speed < DR_TAPE_SPEEDS ? p->tape_speed : 5];
    case DR_SPRAY: return p->spray_ms * 128 / 500;
    default: return 64;
    }
}

int pv_knob_for_param(uint32_t param)
{
    for (int i = 0; i < 6; i++) if (knobs[i].param == param) return i;
    return -1;
}

static void pv_arc_point(int position, int radius, int *x, int *y)
{
    static const int8_t arc[][2] = {
        {-71,71}, {-80,60}, {-88,47}, {-94,34}, {-98,20}, {-100,5},
        {-100,-10}, {-97,-24}, {-92,-38}, {-86,-51}, {-77,-63}, {-67,-74},
        {-56,-83}, {-43,-90}, {-29,-96}, {-15,-99}, {0,-100}, {15,-99},
        {29,-96}, {43,-90}, {56,-83}, {67,-74}, {77,-63}, {86,-51},
        {92,-38}, {97,-24}, {100,-10}, {100,5}, {98,20}, {94,34},
        {88,47}, {80,60}, {71,71}, {71,71},
    };
    int i = position / 4, f = position % 4;
    *x = radius * (arc[i][0] * (4 - f) + arc[i + 1][0] * f) / 400;
    *y = radius * (arc[i][1] * (4 - f) + arc[i + 1][1] * f) / 400;
}

#include "panel_font.h"
#define PV_RGB(r,g,b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
_Static_assert(sizeof pv_glyphs / sizeof pv_glyphs[0] == sizeof pv_chars - 1, "panel font character count");

static int pv_lettering(uint16_t *px, int x, int y, const char *text, uint16_t ink)
{
    int width = 0;
    for (; *text; text++) {
        uint32_t glyph = 0;
        while (pv_chars[glyph] && pv_chars[glyph] != *text) glyph++;
        if (!pv_chars[glyph]) glyph--;
        if (px)
            for (int iy = 0; iy < 9; iy++)
                for (int ix = 0; ix < 10; ix++) {
                    int i = iy * 10 + ix, tx = x + width + ix, ty = y + iy;
                    unsigned a = (pv_glyphs[glyph].alpha[i / 2] >> (i & 1 ? 0 : 4)) & 15u;
                    if (!a || (unsigned)tx >= 240u || (unsigned)ty >= 240u) continue;
                    uint16_t bg = pv_wire(px[ty * 240 + tx]);
                    unsigned inv = 15u - a;
                    unsigned r = ((ink >> 11) * a + (bg >> 11) * inv + 7u) / 15u;
                    unsigned g = (((ink >> 5) & 63u) * a + ((bg >> 5) & 63u) * inv + 7u) / 15u;
                    unsigned b = ((ink & 31u) * a + (bg & 31u) * inv + 7u) / 15u;
                    px[ty * 240 + tx] = pv_wire((uint16_t)((r << 11) | (g << 5) | b));
                }
        width += pv_glyphs[glyph].advance;
    }
    return width;
}

static void pv_center(uint16_t *px, int x, int y, const char *text, uint16_t ink)
{
    pv_lettering(px, x - pv_lettering(0, 0, 0, text, ink) / 2, y, text, ink);
}

static void pv_frame(uint16_t *px, int x, int y, int w, int h, uint16_t fill, uint16_t edge)
{
    pv_rect(px, x + 2, y + 1, w - 4, h - 2, fill);
    pv_rect(px, x + 1, y + 3, w - 2, h - 6, fill);
    pv_rect(px, x + 3, y, w - 6, 1, edge);
    pv_rect(px, x + 3, y + h - 1, w - 6, 1, edge);
    pv_rect(px, x, y + 3, 1, h - 6, edge);
    pv_rect(px, x + w - 1, y + 3, 1, h - 6, edge);
    pv_rect(px, x + 1, y + 1, 2, 1, edge);
    pv_rect(px, x + w - 3, y + 1, 2, 1, edge);
    pv_rect(px, x + 1, y + h - 2, 2, 1, edge);
    pv_rect(px, x + w - 3, y + h - 2, 2, 1, edge);
}

static void draw_knob(uint16_t *px, int cx, int cy, int pos, int selected, uint16_t accent)
{
    if (pos < 0) pos = 0;
    if (pos > 128) pos = 128;
    int x, y;
    for (int dy = -16; dy <= 16; dy++)
        for (int dx = -16; dx <= 16; dx++) {
            int d = dx * dx + dy * dy;
            uint16_t color;
            if (d > 256) continue;
            if (d >= 218) color = accent;
            else if (d >= 193) color = PV_RGB(17,8,29);
            else if (d >= 159) color = dx + dy < -4 ? PV_RGB(152,58,102) : PV_RGB(80,22,57);
            else if (d >= 128) color = dx + dy < -7 ? PV_RGB(172,63,111) : PV_RGB(94,25,65);
            else {
                int light = 25 - (3 * dy + dx + 42) / 3;
                if (light < 0) light = 0;
                if (light > 25) light = 25;
                color = PV_RGB(74 + 57 * light / 25, 19 + 26 * light / 25, 55 + 27 * light / 25);
            }
            if (d >= 118 && d < 168 && dx < -3 && dy < -5)
                color = dx + dy < -15 ? PV_RGB(254,164,161) : PV_RGB(212,130,128);
            if (selected) {
                unsigned r = color >> 11, g = (color >> 5) & 63u, b = color & 31u;
                unsigned light = (r * 5u + g * 2u + b) / 10u;
                if (d >= 218) color = PV_RGB(255,225,81);
                else color = (uint16_t)((light << 11) | (light * 17u / 10u << 5) | light / 4u);
            }
            pv_pixel(px, cx + dx, cy + dy, color);
        }
    if (selected) {
        pv_rect(px, cx - 8, cy - 20, 17, 1, PV_RGB(255,225,81));
        pv_rect(px, cx, cy - 21, 1, 2, col_ink);
    }
    for (int r = 2; r <= 15; r++) {
        pv_arc_point(pos, r, &x, &y);
        pv_rect(px, cx + x, cy + y, 1, 2, PV_RGB(238,233,233));
    }
    pv_rect(px, cx - 1, cy - 1, 3, 3, selected ? PV_RGB(80,60,20) : PV_RGB(80,22,57));
    pv_rect(px, cx - 1, cy - 1, 2, 2, selected ? PV_RGB(210,164,60) : PV_RGB(210,103,156));
}

static const char *const pv_wet_names[DR_WET_MODES] = {"BASELINE", "DELAY", "SLIP"};
static const char *const pv_route_names[DR_ROUTES] = {"INPUT", "BOTH", "LOOP"};

static void pv_toggle(uint16_t *px, int x, int y, const char *title, const char *value,
                      int position, uint16_t accent)
{
    pv_frame(px, x - 35, y, 70, 28, PV_RGB(7,34,45), PV_RGB(52,84,100));
    pv_center(px, x, y + 2, title, PV_RGB(182,182,190));
    for (int i = 0; i < 3; i++)
        pv_rect(px, x - 12 + i * 10 - (i == 1), y + 13, i == 1 ? 7 : 5, 2,
                i == position ? accent : PV_RGB(135,103,179));
    pv_center(px, x, y + 17, value, accent);
}

static void pv_status_led(uint16_t *px, int x, const char *text, uint16_t core, uint16_t halo, uint16_t dim)
{
    for (int dy = -8; dy <= 8; dy++)
        for (int dx = -8; dx <= 8; dx++) {
            int d = dx * dx + dy * dy;
            if (d <= 64) pv_pixel(px, x + dx, 202 + dy, d <= 16 ? core : d <= 36 ? halo : dim);
        }
    pv_center(px, x, 215, text, col_ink);
}

static void pv_draw_performance(uint16_t *pixels, const ds_view *view, const dc_state *panel, int passthrough)
{
    static const char *const buttons[] = {"FX", "AMP", "MOD", "DLY", "REV", "CAB"};
    static const uint16_t accents[] = {PV_RGB(1,247,242), PV_RGB(255,204,120), PV_RGB(240,145,218)};
    static const uint8_t wave[] = {1, 3, 7, 11, 5, 3, 9, 15, 10, 3, 5, 11, 6, 3, 1};
    const uint16_t ink = PV_RGB(240,237,242), dim = PV_RGB(177,177,185);
    const uint16_t mint = PV_RGB(111,247,187);
    uint32_t wet = view->params.wet_mode;
    int alternate = wet != DR_WET_BASELINE;
    int tape = view->params.loop_mode == DR_LOOP_TAPE;
    int stepped_clock = tape || view->params.shared_clock;
    uint32_t selected = panel->selected;
    int cursor = panel->panel_nav ? panel->panel_cursor : -1;
    pv_rect(pixels, 0, 0, 240, 240, PV_RGB(10,10,20));
    pv_frame(pixels, 4, 4, 232, 232, PV_RGB(3,15,24), PV_RGB(83,37,81));
    pv_rect(pixels, 12, 5, 216, 1, PV_RGB(38,16,45));
    pv_rect(pixels, 15, 4, 180, 1, PV_RGB(158,72,141));
    pv_rect(pixels, 16, 235, 208, 1, PV_RGB(128,46,111));
    pv_lettering(pixels, 12, 12, "DISPOSITION", mint);
    const char *title = "PERFORMANCE";
    pv_lettering(pixels, 228 - pv_lettering(0, 0, 0, title, ink), 12, title, ink);
    pv_rect(pixels, 12, 24, 216, 1, PV_RGB(86,48,113));
    pv_center(pixels, 47, 30, "WET", accents[0]);
    pv_center(pixels, 120, 30, view->params.shared_clock ? "SHARED" : "LEGACY", accents[1]);
    pv_center(pixels, 193, 30, "LOOP", accents[2]);

    for (int i = 0; i < DC_PANEL_KNOBS; i++) {
        int sel = cursor < 0 ? knobs[i].param == selected : cursor == i;
        uint32_t param = dc_parameter(&view->params, knobs[i].param);
        int pos = pv_dial_position(param, &view->params);
        uint16_t accent = accents[i % 3];
        const char *caption = alternate && knobs[i].param == DR_DELAY ? "TIME" :
                              alternate && knobs[i].param == DR_REVERB ? "MODIFY" :
                              param == DR_TAPE_LENGTH ? "LENGTH" :
                              param == DR_TAPE_SPEED ? "MODIFY" : knobs[i].label;
        int x = knobs[i].x, y = knobs[i].y;
        draw_knob(pixels, x, y, pos, sel, accent);
        pv_center(pixels, x, y + 18, caption, sel ? PV_RGB(255,225,81) : ink);
        pv_lettering(pixels, x + 19, y - 3, buttons[i], dim);
    }

    const char *wet_name = wet < DR_WET_MODES ? pv_wet_names[wet] : "UNKNOWN";
    pv_toggle(pixels, 47, 135, "WET MODE", wet_name, (int)wet,
              cursor == DC_PANEL_WET ? col_ink : accents[0]);
    pv_toggle(pixels, 193, 135, "LOOP MODE", tape ? "TAPE" : "GRAINS", tape ? 1 : 0,
              cursor == DC_PANEL_LOOP ? col_ink : accents[2]);
    int routed = !passthrough && tape && view->params.shared_clock && view->params.routing < DR_ROUTES;
    pv_toggle(pixels, 120, 135, "ROUTE", routed ? pv_route_names[view->params.routing] : "N/A",
              routed ? view->params.routing : -1, cursor == DC_PANEL_ROUTE ? col_ink : accents[1]);

    char val[24];
    selected = dc_parameter(&view->params, selected);
    dc_value(val, &view->params, selected);
    pv_frame(pixels, 12, 166, 216, 23, PV_RGB(7,34,45), PV_RGB(52,84,100));
    const char *name = dc_name(selected);
    const char *help = dc_help(&view->params, selected);
    if (cursor >= 0) {
        if (cursor < DC_PANEL_KNOBS) name = dc_name(dc_parameter(&view->params, dc_panel_knobs[cursor]));
        else name = cursor == DC_PANEL_WET ? "WET MODE" : cursor == DC_PANEL_ROUTE ? "ROUTE" : "LOOP MODE";
        val[0] = '\0';
        help = passthrough && cursor >= DC_PANEL_KNOBS ? "UNAVAILABLE IN PASSTHROUGH" :
               cursor == DC_PANEL_LOOP && view->params.frozen ? "RELEASE CAPTURE TO CHANGE" :
               cursor == DC_PANEL_ROUTE && !routed ? "REQUIRES SHARED TAPE" :
               panel->panel_nav == 2 ? "TURN TO SET / PRESS NEXT" : "TURN TO MOVE / PRESS SELECT";
    }
    pv_lettering(pixels, 17, 169, name, mint);
    int value_x = 17 + pv_lettering(0, 0, 0, name, mint) + 6;
    pv_lettering(pixels, value_x > 89 ? value_x : 89, 169, val, ink);
    if (view->fault || view->late || view->lcd_timeouts)
        help = view->fault ? "AUDIO MUTED" : "CHECK AUDIO";
    else if (view->input_peak >= 0x7f0000u) help = "INPUT CLIP";
    else if (view->rejected) help = "GRAIN LIMIT";
    pv_lettering(pixels, 17, 180, help, dim);

    int enabled = !passthrough && !view->fault;
    unsigned leds = ds_status_leds(&view->params, enabled, view->loop_pulse);
    int wet_on = leds & DS_LED_WET;
    int loop_on = leds & DS_LED_LOOP;
    pv_status_led(pixels, 47, wet_on ? "WET ON" : "WET OFF",
                  wet_on ? 0x27ff : 0x31a6, wet_on ? 0x12cf : 0x2165, 0x09a8);
    pv_status_led(pixels, 193, !enabled || view->params.bypass ? "LOOP N/A" : view->params.frozen ? "HELD" :
             stepped_clock && view->tape_fresh < DR_CAPACITY ? "REFILLING" : "LISTENING",
             loop_on ? 0xf986 : 0x31a6, loop_on ? 0x680c : 0x2165,
             loop_on && view->params.frozen && view->loop_pulse ? 0x680c : 0x3809);
    /* Etched artwork, not audio telemetry. */
    for (int i = 0; i < (int)sizeof wave; i++)
        pv_rect(pixels, 99 + i * 3, 205 - wave[i] / 2, 1, wave[i],
                i >= 5 && i <= 9 ? 0x826f : 0x4130);
    pv_center(pixels, 120, 226, cursor >= 0 ? "HOME TO CANCEL" : "HOLD PARA TO SELECT", dim);
}

void pv_draw(uint16_t *pixels, const ds_view *view, uint32_t selected)
{
    const dc_state panel = {.selected = (uint8_t)selected};
    pv_draw_performance(pixels, view, &panel, 0);
}

static void pv_switches(uint16_t *pixels, const dc_state *panel, int passthrough)
{
    uint32_t selected = panel->switch_row;
    uint32_t mode = panel->params.wet_mode;
    static const struct { const char *name, *positions, *note; } rows[DC_SWITCH_ROWS] = {
        {"WET MODE", "BASELINE / DELAY / SLIP", "REVERB UNAVAILABLE"},
        {"ROUTING", "INPUT / BOTH / LOOP", "REQUIRES SHARED TAPE"},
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
        int route = i == DC_ROUTE_ROW && !passthrough &&
                    panel->params.shared_clock && panel->params.loop_mode == DR_LOOP_TAPE;
        pv_text(pixels, 15, y + 13, rows[i].positions, 1, col_dim);
        const char *active = pv_wet_names[mode < DR_WET_MODES ? mode : DR_WET_BASELINE];
        pv_text(pixels, i == 3 ? 202 : 160, y, wet ? active : loop ?
                (panel->params.loop_mode == DR_LOOP_TAPE ? "TAPE" : "GRAINS") :
                clock ? (panel->params.shared_clock ? "SHARED" : "LEGACY") :
                route ? pv_route_names[panel->params.routing] :
                i == 3 ? "LIVE" : "UNAVAILABLE", 1, wet || loop || clock || route || i == 3 ? col_mint : col_amb);
        if (i == selected) pv_text(pixels, 8, 184,
                (i == DC_WET_ROW || i == DC_LOOP_ROW || i == DC_CLOCK_ROW) && passthrough ?
                "UNAVAILABLE IN PASSTHROUGH" : (loop || clock) && panel->params.frozen ?
                "RELEASE CAPTURE TO CHANGE" : loop && panel->params.shared_clock ?
                "SHARED CLOCK KEEPS CAPTURE" : route ? "APPLIES WITH WET AND LOOP ON" :
                rows[i].note, 1, col_ink);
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
    int route = panel->route_picker;
    const char *const *names = clock ? clock_names : loop ? loop_names : route ? pv_route_names : pv_wet_names;
    uint32_t count = clock ? 2 : loop ? DR_LOOP_MODES : route ? DR_ROUTES : DR_WET_MODES;
    uint32_t choice = clock ? panel->clock_choice : loop ? panel->loop_choice :
                      route ? panel->route_choice : panel->wet_choice;
    uint32_t active = clock ? !panel->params.shared_clock :
                      loop ? panel->params.loop_mode : route ? panel->params.routing : panel->params.wet_mode;
    pv_text(pixels, 8, 32, clock ? "SELECT CLOCK MODE" : loop ? "SELECT LOOP MODE" :
            route ? "SELECT ROUTING" : "SELECT WET MODE", 2, col_ink);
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
            loop ? "ENV AND STRETCH UNAVAILABLE" : route ? "APPLIES WITH WET AND LOOP ON" :
            "REVERB UNAVAILABLE", 1, col_amb);
}

void pv_draw_panel(uint16_t *pixels, const ds_view *view, const dc_state *panel, int passthrough)
{
    int on_panel = panel->view == DC_PEDAL_VIEW;
    int picker = panel->wet_picker || panel->loop_picker || panel->clock_picker || panel->route_picker;
    if (on_panel && !picker) {
        pv_draw_performance(pixels, view, panel, passthrough);
    } else if (on_panel || panel->view == DC_SWITCHES_VIEW || panel->view == DC_DIPS_VIEW) {
        int dips = panel->view == DC_DIPS_VIEW;
        int editable = !dips && !passthrough && (panel->switch_row == DC_WET_ROW ||
                       (panel->switch_row == DC_ROUTE_ROW && panel->params.shared_clock &&
                        panel->params.loop_mode == DR_LOOP_TAPE) ||
                       ((panel->switch_row == DC_LOOP_ROW || panel->switch_row == DC_CLOCK_ROW) &&
                        !panel->params.frozen));
        for (uint32_t i = 0; i < 240u*240u; i++) pixels[i] = pv_wire(col_bg);
        pv_text(pixels, 8, 8, "DISPOSITION", 1, col_mint);
        pv_text(pixels, 164, 8, on_panel ? "PEDAL" : dips ? "DIP SWITCHES" : "SWITCHES", 1, col_vio);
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
                             view->params.bypass ? "BYPASS" : view->params.wet_off ? "WET OFF" :
                             view->params.frozen ? "HOLD" : "CAPTURE";
        pv_text(pixels, 184, 222, status, 1, view->fault || view->late || view->lcd_timeouts ?
                col_red : col_amb);
    } else {
        ds_draw(pixels, view, panel->selected, passthrough);
    }
}
