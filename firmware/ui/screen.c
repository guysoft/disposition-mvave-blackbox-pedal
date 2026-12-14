/* SPDX-License-Identifier: GPL-3.0-only */
#include "screen.h"

static const char ds_chars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-./%?";
/* Original compact five-column glyphs, seven rows, most significant column first. */
static const uint8_t ds_letters[][7] = {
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
    {1,2,2,4,8,8,16}, {25,25,2,4,8,19,19}, {14,17,1,2,4,0,4},
};
_Static_assert(sizeof(ds_letters) / sizeof(ds_letters[0]) == sizeof(ds_chars) - 1u,
               "glyph mapping mismatch");

static uint16_t ds_wire(uint16_t value)
{
    return (uint16_t)((value << 8) | (value >> 8));
}

static void ds_pixel(uint16_t *pixels, int x, int y, uint16_t color)
{
    if ((unsigned)x < 240u && (unsigned)y < 240u) pixels[y * 240 + x] = ds_wire(color);
}

static void ds_rect(uint16_t *p, int x, int y, int width, int height, uint16_t color)
{
    for (int row = y; row < y + height; row++)
        for (int col = x; col < x + width; col++) ds_pixel(p, col, row, color);
}

static void ds_text(uint16_t *pixels, int x, int y, const char *text, int scale, uint16_t color)
{
    for (; *text && x + 5 * scale <= 240; text++, x += 6 * scale) {
        uint32_t index = 0;
        while (ds_chars[index] && ds_chars[index] != *text) index++;
        if (!ds_chars[index]) index = sizeof(ds_chars) - 2u;
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (ds_letters[index][row] & (1u << (4 - col)))
                    ds_rect(pixels, x + col * scale, y + row * scale, scale, scale, color);
    }
}

void ds_snapshot(ds_view *view, const dr_engine *engine)
{
    view->params = engine->params;
    view->valid = engine->valid;
    view->write = engine->write;
    if (engine->params.loop_mode != DR_LOOP_GRAINS)
        view->source = (engine->write - engine->valid + engine->tape_phase / DR_CODEC_RATE) & DR_MASK;
    else
        view->source = engine->valid ? (engine->source_phase >> 16) % engine->valid : 0;
    view->tape_fresh = engine->tape_fresh;
    view->loop_cycles = engine->loop_cycles;
    view->tape_capture_clock = engine->tape_capture_clock;
    view->tape_mixed = engine->tape_mixed;
    view->rejected = engine->rejected;
    for (uint32_t k = 0; k < DR_GRAINS; k++) view->grains[k] = engine->grains[k];
    for (uint32_t k = 0; k < DR_WAVE; k++) view->peaks[k] = engine->peaks[k];
}

void ds_draw(uint16_t *pixels, const ds_view *v, uint32_t selected, int passthrough)
{
    const uint16_t bg = 0x08a3, ink = 0xdf3b, mint = 0x9f38, violet = 0xad5c;
    const uint16_t dim = 0x632e, amber = 0xe5ae, red = 0xf9c7;
    for (uint32_t i = 0; i < 240u * 240u; i++) pixels[i] = ds_wire(bg);
    ds_text(pixels, 10, 10, "DISPOSITION", 1, mint);
    ds_text(pixels, 154, 10, passthrough ? "PASSTHRU" : v->params.frozen ? "FROZEN" : "LISTENING", 1, violet);
    ds_rect(pixels, 10, 25, 220, 1, dim);
    int source = 12 + (int)(v->source * 216u / DR_CAPACITY);
    int tape = v->params.loop_mode != DR_LOOP_GRAINS;
    int spread = (int)((uint32_t)v->params.spray_ms * DR_RATE / 1000u * 216u / DR_CAPACITY);
    for (int x = 12; !tape && x < 228; x++) {
        int distance = x - source;
        if (distance < 0) distance = -distance;
        if (distance > 108) distance = 216 - distance;
        if (distance <= spread) ds_rect(pixels, x, 40, 1, 106, 0x1928);
    }
    ds_rect(pixels, 12, 115, 216, 1, dim);
    for (uint32_t k = 0; k < DR_WAVE; k++) {
        if ((tape || v->params.shared_clock) && k * 256u >= v->valid) break;
        int x = 12 + (int)(k * 216u / DR_WAVE);
        int height = (int)((uint32_t)v->peaks[k] * 30u / 32768u);
        ds_rect(pixels, x, 115 - height, 1, height * 2 + 1, dim);
    }
    uint32_t count = 0;
    for (uint32_t k = 0; k < DR_GRAINS; k++) {
        const dr_grain *g = &v->grains[k];
        if (g->age >= g->duration) continue;
        count++;
        int x = 12 + (int)((g->phase >> 16) * 216u / DR_CAPACITY);
        int y = 45 + (int)(g->id % 5u) * 10;
        int length = (int)(g->duration * 100u / DR_RATE);
        if (length < 3) length = 3;
        if (length > 25) length = 25;
        uint16_t color = dr_envelope(g) > 12000u ? mint : dim;
        for (int n = 0; n < length; n++) {
            int tx = x + (g->step < 0 ? n : -n);
            if (tx >= 12 && tx < 228) ds_pixel(pixels, tx, y, color);
        }
        if (g->step) {
            int direction = g->step < 0 ? 1 : -1;
            ds_pixel(pixels, x + direction * 2, y - 1, color);
            ds_pixel(pixels, x + direction * 2, y + 1, color);
        }
        ds_rect(pixels, x, 109, 1, 13, color);
    }
    if (!tape || (v->params.frozen && v->valid)) ds_rect(pixels, source, 37, 1, 115, violet);
    if (!v->params.frozen && !passthrough)
        ds_rect(pixels, 12 + (int)(v->write * 216u / DR_CAPACITY), 104, 1, 25, amber);
    char value[24], number[2] = {(char)('0' + count), 0};
    if (tape) {
        ds_text(pixels, 12, 156, v->params.loop_mode == DR_LOOP_ENV ? "ENV" :
                v->params.loop_mode == DR_LOOP_STRETCH ? "STRETCH" : "TAPE", 1, mint);
        ds_text(pixels, 60, 156, v->params.frozen ?
                (v->tape_mixed ? "/ MIXED" : "/ CAPTURE") :
                (v->tape_fresh < DR_CAPACITY ? "/ REFILLING" : "/ WINDOW"), 1, mint);
        if (!v->params.frozen || v->valid) {
            if (v->params.frozen)
                dc_tape_ratio(value, v->params.tape_clock, v->tape_capture_clock);
            else dc_tape_window(value, DR_CAPACITY, v->params.tape_clock);
            ds_text(pixels, 168, 156, value, 1, dim);
        }
    } else {
        ds_text(pixels, 12, 156, number, 1, mint);
        ds_text(pixels, 24, 156, "GRAINS", 1, mint);
        if (v->params.shared_clock) {
            if (v->params.frozen && v->valid) {
                dc_tape_ratio(value, v->params.tape_clock, v->tape_capture_clock);
                if (v->tape_mixed) ds_text(pixels, 73, 156, "MIXED", 1, dim);
            } else {
                dc_tape_window(value, DR_CAPACITY, v->params.tape_clock);
                if (!v->params.frozen && v->tape_fresh < DR_CAPACITY)
                    ds_text(pixels, 73, 156, "REFILLING", 1, dim);
            }
            ds_text(pixels, 168, 156, value, 1, dim);
        } else ds_text(pixels, 142, 156, "1.49S MEMORY", 1, dim);
    }
    ds_rect(pixels, 12, 171, 216, 1, dim);
    selected = dc_parameter(&v->params, selected);
    ds_text(pixels, 12, 179, dc_name(selected), 1, violet);
    dc_value(value, &v->params, selected);
    ds_text(pixels, 96, 176, value, 2, ink);
    ds_text(pixels, 12, 198, dc_help(&v->params, selected), 1, ink);
    ds_text(pixels, 12, 222, v->params.bypass || passthrough || v->params.wet_off ?
            "WET OFF" : v->params.wet_frozen ? "WET HOLD" : "WET ON", 1, mint);
    ds_text(pixels, 156, 222, v->params.frozen ? "RELEASE" : "CAPTURE", 1, violet);
    if (v->input_peak >= 0x7f0000u) ds_text(pixels, 12, 31, "INPUT CLIP", 1, red);
    else if (v->rejected) ds_text(pixels, 12, 31, "GRAIN LIMIT", 1, amber);
    if (v->fault || v->late || v->lcd_timeouts)
        ds_text(pixels, 102, 31, v->fault ? "AUDIO MUTED" : "CHECK HEALTH", 1, red);
    if (passthrough) ds_text(pixels, 48, 75, "GUITAR INPUT TEST", 1, amber);
}
