/* SPDX-License-Identifier: GPL-3.0-only */
#include "../firmware/ui/pedal_view.h"

#ifdef __wasm__
#include <stddef.h>
/* Compiler-generated structure copies in the freestanding build. */
void *memcpy(void *dst, const void *src, size_t count)
{
    for (size_t i = 0; i < count; i++) ((uint8_t *)dst)[i] = ((const uint8_t *)src)[i];
    return dst;
}
void *memset(void *dst, int value, size_t count)
{
    for (size_t i = 0; i < count; i++) ((uint8_t *)dst)[i] = (uint8_t)value;
    return dst;
}
#endif

static dr_engine engine;
static dr_audio audio;
static struct { ds_view view; dc_state panel; } state;
static uint16_t pixels[240 * 240];
static uint32_t phase, ms, seen_cycles, pulse_start;
static uint32_t peak, shown_peak;

uint32_t emu_rate(void) { return DR_CODEC_RATE; }
uint32_t emu_state_size(void) { return sizeof state; }
void *emu_state(void) { return &state; }
uint32_t emu_view(void) { return state.panel.view; }

void emu_init(void)
{
    dr_init(&engine);
    dr_params startup = engine.params;
    startup.shared_clock = 1;
    startup.wet_mode = DR_WET_REVERB;
    startup.loop_mode = DR_LOOP_TAPE;
    dr_configure(&engine, startup);
    audio = (dr_audio){0};
    dc_init(&state.panel, engine.params);
    state.panel.view = DC_PEDAL_VIEW;
    state.panel.selected = DR_DELAY;
    phase = ms = seen_cycles = peak = shown_peak = 0;
    pulse_start = 0u - 310u;
}

int32_t emu_sample(int32_t input, uint16_t keys, int32_t steps)
{
    phase += 1000u;
    if (phase >= DR_CODEC_RATE) {
        phase -= DR_CODEC_RATE;
        ms++;
        if (dc_tick(&state.panel, keys, steps)) dr_configure(&engine, state.panel.params);
        if (engine.loop_cycles != seen_cycles && ms - pulse_start >= 310u) {
            seen_cycles = engine.loop_cycles;
            pulse_start = ms;
        }
        if (ms % 120u == 0) {
            shown_peak = peak;
            peak = 0;
        }
    }
    uint32_t magnitude = input < 0 ? 0u - (uint32_t)input : (uint32_t)input;
    if (magnitude > peak) peak = magnitude;
    return dr_audio_sample(&audio, &engine, input, 32768, 1);
}

/* True when the next sample consumes encoder steps. */
int emu_tick_due(void) { return phase + 1000u >= DR_CODEC_RATE; }

void emu_snapshot(void)
{
    ds_snapshot(&state.view, &engine);
    state.view.input_peak = shown_peak;
    state.view.loop_pulse = ms - pulse_start < 180u;
}

const uint16_t *emu_draw(void)
{
    pv_draw_panel(pixels, &state.view, &state.panel, 0);
    return pixels;
}
