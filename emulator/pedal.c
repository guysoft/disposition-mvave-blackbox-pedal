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
static struct {
    uint32_t version, count, clock, mode;
    int16_t pcm[DR_CAPACITY];
} saved;

void *emu_loop(void) { return &saved; }
uint32_t emu_loop_capacity(void) { return sizeof saved; }
uint32_t emu_loop_save(void)
{
    if (!state.panel.params.frozen || !engine.params.frozen || !engine.valid) return 0;
    /* Same PCM layout; version 2 also marks an overdub-protected loop. */
    saved.version = state.panel.loop_layered ? 2u : 1u;
    saved.count = engine.valid;
    saved.clock = engine.tape_capture_clock;
    saved.mode = engine.params.loop_mode;
    uint32_t oldest = (engine.write - engine.valid) & DR_MASK;
    for (uint32_t i = 0; i < saved.count; i++) saved.pcm[i] = engine.memory[(oldest + i) & DR_MASK];
    return 16u + saved.count * 2u;
}

int emu_loop_restore(uint32_t length)
{
    if ((saved.version != 1 && saved.version != 2) || !saved.count || saved.count > DR_CAPACITY ||
        saved.clock >= DR_TAPE_CLOCKS || saved.mode < DR_LOOP_TAPE ||
        saved.mode >= DR_LOOP_MODES || length != 16u + saved.count * 2u) return 0;
    dr_params p = engine.params;
    p.tape_clock = (uint8_t)saved.clock;
    p.loop_mode = (uint8_t)saved.mode;
    dr_configure(&engine, p);
    for (uint32_t i = 0; i < saved.count; i++) engine.memory[i] = saved.pcm[i];
    engine.valid = engine.tape_fresh = saved.count;
    engine.write = saved.count & DR_MASK;
    p.frozen = 1;
    dr_configure(&engine, p);
    state.panel.params = engine.params;
    state.panel.loop_layered = saved.version == 2;
    return 1;
}

uint32_t emu_hold(void) { return state.panel.params.frozen; }
uint32_t emu_confirm(void) { return state.panel.confirm_ms != 0; }
uint32_t emu_dub_status(void)
{
    return engine.params.overdub ? 2u :
        engine.valid && dr_can_overdub(&state.panel.params) ? 1u : 0u;
}

uint32_t emu_rate(void) { return DR_CODEC_RATE; }
uint32_t emu_state_size(void) { return sizeof state; }
void *emu_state(void) { return &state; }
uint32_t emu_view(void) { return state.panel.view; }
uint32_t emu_leds(void)
{
    return ds_status_leds(&state.view.params, 1, state.view.loop_pulse);
}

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

static int32_t sample_right;

/* Right channel of the last emu_sample call; does not advance the engine. */
int32_t emu_sample_right(void) { return sample_right; }

int32_t emu_sample(int32_t input, uint16_t keys, int32_t steps)
{
    phase += 1000u;
    if (phase >= DR_CODEC_RATE) {
        phase -= DR_CODEC_RATE;
        ms++;
        if (dc_tick(&state.panel, keys, steps) ||
            engine.params.frozen != state.panel.params.frozen)
            dr_configure(&engine, state.panel.params);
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
    dr_frame output = dr_audio_frame(&audio, &engine, input, 32768, 1);
    sample_right = output.right;
    return output.left;
}

/* True when the next sample consumes encoder steps. */
int emu_tick_due(void) { return phase + 1000u >= DR_CODEC_RATE; }

void emu_snapshot(void)
{
    ds_snapshot(&state.view, &engine);
    state.view.battery = 88; /* Simulated 87%; no BlackBox ADC in the browser. */
    state.view.input_peak = shown_peak;
    state.view.loop_pulse = ms - pulse_start < 180u;
}

const uint16_t *emu_draw(void)
{
    pv_draw_panel(pixels, &state.view, &state.panel, 0);
    return pixels;
}
