/* SPDX-License-Identifier: GPL-3.0-only */
#include "realtime.h"

static int32_t dr_limit(int32_t value, int32_t low, int32_t high)
{
    return value < low ? low : value > high ? high : value;
}

int16_t dr_sat(int32_t value)
{
    return (int16_t)dr_limit(value, -32768, 32767);
}

int32_t dr_rj24(uint32_t word)
{
    uint32_t value = word & 0xffffffu;
    return value & 0x800000u ? (int32_t)value - 0x1000000 : (int32_t)value;
}

#define DR_FADE_SAMPLES (DR_RATE * 80u / 1000u)
#define DR_TAP_FADE (DR_RATE * 20u / 1000u)
void dr_configure(dr_engine *engine, dr_params p)
{
    p.size_ms = dr_limit(p.size_ms, 15, 350);
    p.density = dr_limit(p.density, 1, 60);
    p.spray_ms = dr_limit(p.spray_ms, 0, 500);
    p.rate_q16 = dr_limit(p.rate_q16, -131072, 131072);
    p.scan_milli = dr_limit(p.scan_milli, -1000, 1000);
    p.mix = dr_limit(p.mix, 0, 32767);
    p.delay = dr_limit(p.delay, 0, 24576);
    p.reverb = dr_limit(p.reverb, 0, 24576);
    p.clock_milli = p.clock_milli < 750 ? 500 : p.clock_milli > 1500 ? 2000 : 1000;
    p.frozen = p.frozen != 0;
    p.bypass = p.bypass != 0;
    p.wet_mode = p.wet_mode == DR_WET_DELAY ? DR_WET_DELAY : DR_WET_BASELINE;
    p.delay_ms = dr_limit(p.delay_ms, DR_DELAY_MIN_MS, DR_DELAY_MAX_MS);
    p.feedback = dr_limit(p.feedback, 0, 32768);
    if (p.wet_mode == DR_WET_DELAY) {
        engine->delay_target = (uint32_t)p.delay_ms * DR_RATE / (uint32_t)p.clock_milli;
        if (engine->params.wet_mode != p.wet_mode) {
            engine->delay_length = engine->delay_target;
            engine->delay_fade = engine->delay_filled = engine->wet_delay_write = 0;
        }
    }
    if (p.frozen != engine->params.frozen) {
        engine->prev_frozen = engine->params.frozen;
        engine->fade_remain = DR_FADE_SAMPLES;
        engine->fade_anchor = engine->last_out;
    }
    int32_t old_clock = engine->params.clock_milli;
    if (old_clock > 0 && p.clock_milli != old_clock) {
        for (uint32_t k = 0; k < DR_GRAINS; k++) {
            dr_grain *g = &engine->grains[k];
            if (g->age >= g->duration) continue;
            g->step = g->step * p.clock_milli / old_clock;
            g->duration = g->duration * (uint32_t)old_clock / (uint32_t)p.clock_milli;
            g->age = g->age * (uint32_t)old_clock / (uint32_t)p.clock_milli;
        }
    }
    engine->params = p;
}

void dr_init(dr_engine *engine)
{
    /* Explicit clear also works without a hosted libc on the target. */
    uint8_t *bytes = (uint8_t *)engine;
    for (uint32_t i = 0; i < sizeof(*engine); i++) bytes[i] = 0;
    engine->rng = 0x4453504eu;
    engine->source_phase = (DR_CAPACITY / 2u) << 16;
    engine->birth_phase = DR_RATE * 1000u;
    dr_configure(engine, (dr_params){
        .size_ms = 160, .density = 35, .spray_ms = 50,
        .rate_q16 = 65536, .scan_milli = 80,
        .mix = 20000, .delay = 8000, .reverb = 9000, .clock_milli = 1000,
        .delay_ms = 180, .feedback = 18000,
    });
}

uint32_t dr_envelope(const dr_grain *grain)
{
    if (grain->duration < 2u || grain->age >= grain->duration) return 0;
    uint32_t p = grain->age * 65535u / (grain->duration - 1u);
    /* Parabolic window, bounded Q15. No per-sample transcendental calls. */
    return p * (65535u - p) >> 15;
}

static void dr_birth(dr_engine *engine)
{
    for (uint32_t i = 0; i < DR_GRAINS; i++) {
        dr_grain *g = &engine->grains[i];
        if (g->age < g->duration) continue;
        engine->rng ^= engine->rng << 13;
        engine->rng ^= engine->rng >> 17;
        engine->rng ^= engine->rng << 5;
        int32_t random = (int32_t)(engine->rng & 65535u) - 32768;
        int32_t spread = engine->params.spray_ms * (int32_t)DR_RATE / 1000;
        int32_t start = (int32_t)((engine->source_phase >> 16) % engine->valid) +
                        random * spread / 32768;
        start %= (int32_t)engine->valid;
        if (start < 0) start += (int32_t)engine->valid;
        *g = (dr_grain){
            .phase = (uint32_t)start << 16,
            .duration = (uint32_t)(engine->params.size_ms * (int32_t)DR_RATE /
                                  engine->params.clock_milli),
            .step = engine->params.rate_q16 / 1000 * engine->params.clock_milli +
                    engine->params.rate_q16 % 1000 * engine->params.clock_milli / 1000,
            .id = ++engine->serial,
        };
        return;
    }
    engine->rejected++;
}

static int32_t dr_space(dr_engine *engine, int32_t input)
{
    static const uint32_t lengths[4] = {1499, 1601, 1867, 1999};
    uint32_t length = 180u * DR_RATE / (uint32_t)engine->params.clock_milli;
    uint32_t read = (engine->delay_write - length) & 16383u;
    int32_t echo = engine->delay_line[read];
    engine->delay_line[engine->delay_write] = dr_sat(input + echo * 18000 / 32768);
    engine->delay_write = (engine->delay_write + 1u) & 16383u;
    int32_t feed = input + echo * engine->params.delay / 32768;
    int32_t tail = 0;
    for (uint32_t k = 0; k < 4u; k++) {
        length = lengths[k] * 1000u / (uint32_t)engine->params.clock_milli;
        uint32_t pos = engine->comb_write[k];
        int32_t delayed = engine->comb[k][(pos - length) & 4095u];
        engine->comb_damp[k] += (delayed - engine->comb_damp[k]) / 4;
        engine->comb[k][pos] = dr_sat(feed / 4 + engine->comb_damp[k] * 25000 / 32768);
        engine->comb_write[k] = (pos + 1u) & 4095u;
        tail += delayed;
    }
    return feed + (tail / 4) * engine->params.reverb / 32768;
}

static int32_t dr_delay_tap(const dr_engine *engine, uint32_t length)
{
    return length <= engine->delay_filled ?
        engine->wet_delay_line[(engine->wet_delay_write - length) & 16383u] : 0;
}

static int32_t dr_delay_echo(dr_engine *engine, int16_t input)
{
    /* Crossfade fixed taps instead of moving a read head. A new target
     * waits for the current crossfade, so rapid turns never reset its phase. */
    if (!engine->delay_fade && engine->delay_target != engine->delay_length) {
        engine->delay_fade = DR_TAP_FADE;
        engine->delay_next = engine->delay_target;
    }
    int32_t echo = dr_delay_tap(engine, engine->delay_length);
    if (engine->delay_fade) {
        int32_t next = dr_delay_tap(engine, engine->delay_next);
        --engine->delay_fade;
        echo += (next - echo) * (int32_t)(DR_TAP_FADE - engine->delay_fade) / (int32_t)DR_TAP_FADE;
        if (!engine->delay_fade) engine->delay_length = engine->delay_next;
    }
    engine->wet_delay_line[engine->wet_delay_write] =
        dr_sat(input + echo * engine->params.feedback / 32768);
    engine->wet_delay_write = (engine->wet_delay_write + 1u) & 16383u;
    if (engine->delay_filled < 16384u) engine->delay_filled++;
    return echo;
}

int16_t dr_process(dr_engine *engine, int16_t input)
{
    int delay = engine->params.wet_mode == DR_WET_DELAY;
    int32_t echo = delay ? dr_delay_echo(engine, input) : 0;
    int32_t dry = (int32_t)input * (32767 - engine->params.mix);
    if (!engine->params.frozen) {
        int16_t captured = delay && !engine->params.bypass ?
            dr_sat((dry + echo * engine->params.mix) / 32768) : input;
        uint32_t bin = engine->write >> 8;
        uint32_t magnitude = (uint32_t)(captured < 0 ? -(int32_t)captured : captured);
        if (!(engine->write & 255u)) engine->peaks[bin] = 0;
        if (magnitude > engine->peaks[bin]) engine->peaks[bin] = (uint16_t)magnitude;
        engine->memory[engine->write] = captured;
        engine->write = (engine->write + 1u) & DR_MASK;
        if (engine->valid < DR_CAPACITY) engine->valid++;
    }
    if (engine->valid) {
        engine->birth_phase += (uint32_t)(engine->params.density * engine->params.clock_milli);
        if (engine->birth_phase >= DR_RATE * 1000u) {
            engine->birth_phase -= DR_RATE * 1000u;
            dr_birth(engine);
        }
    } else if (!delay) {
        return input;
    }
    int32_t wet = 0;
    for (uint32_t i = 0; i < DR_GRAINS; i++) {
        dr_grain *g = &engine->grains[i];
        if (g->age >= g->duration) continue;
        uint32_t limit = engine->valid << 16;
        if (engine->valid < DR_CAPACITY) g->phase %= limit;
        uint32_t index = g->phase >> 16;
        uint32_t next = (index + 1u) % engine->valid;
        int32_t a = engine->memory[index], b = engine->memory[next];
        int32_t value = a + (b - a) * (int32_t)((g->phase & 65535u) >> 1) / 32768;
        wet += value * (int32_t)dr_envelope(g) / 32768;
        if (engine->valid == DR_CAPACITY) {
            g->phase = (g->phase + (uint32_t)g->step) & DR_PHASE_MASK;
        } else {
            uint32_t amount = (uint32_t)(g->step < 0 ? -g->step : g->step) % limit;
            g->phase = (g->phase + (g->step < 0 ? limit - amount : amount)) % limit;
        }
        g->age++;
    }
    int32_t scan = engine->params.scan_milli * 65536 / 1000;
    scan = scan / 1000 * engine->params.clock_milli +
           scan % 1000 * engine->params.clock_milli / 1000;
    engine->source_phase = (engine->source_phase + (uint32_t)scan) & DR_PHASE_MASK;
    if (delay && !engine->params.frozen) wet = 0;
    /* Average is bounded by a full-scale grain sample. Sum in sample units
     * for the Delay branch so neither Q15 product sum can overflow. */
    int32_t mixed = (dry + wet / 8 * engine->params.mix) / 32768;
    int16_t effected = delay ? dr_sat(mixed + echo * engine->params.mix / 32768) :
                               dr_sat(dr_space(engine, mixed));
    int16_t out = engine->params.bypass ? (int16_t)input : effected;
    if (engine->fade_remain) {
        out = (int16_t)(((int32_t)engine->fade_anchor * (int32_t)engine->fade_remain +
                         (int32_t)out * (DR_FADE_SAMPLES - engine->fade_remain)) / DR_FADE_SAMPLES);
        engine->fade_remain--;
    }
    engine->last_out = out;
    return out;
}

int32_t dr_gain24(int32_t sample, uint32_t gain)
{
    if (gain > 16384u) gain = 16384u; /* physical maximum: -6 dB */
    sample = dr_limit(sample, -8388608, 8388607);
    return sample / 32768 * (int32_t)gain + sample % 32768 * (int32_t)gain / 32768;
}

int32_t dr_audio_sample(dr_audio *audio, dr_engine *engine, int32_t input,
                        uint32_t gain, int granular)
{
    input = dr_limit(input, -8388608, 8388607);
    int32_t output = input;
    if (granular) {
        static const int32_t taps[7] = {-1024, 0, 9216, 16384, 9216, 0, -1024};
        audio->history[audio->at] = (int16_t)(input / 256);
        audio->at = (audio->at + 1u) % 7u;
        if (!audio->phase) {
            int32_t filtered = 0;
            for (uint32_t k = 0; k < 7u; k++)
                filtered += audio->history[(audio->at + k) % 7u] * taps[k];
            audio->previous = audio->current;
            audio->current = dr_process(engine, dr_sat(filtered / 32768));
        }
        int32_t wet = audio->phase ? audio->current : ((int32_t)audio->previous + audio->current) / 2;
        if (!engine->params.bypass) output = wet * 256;
        audio->phase ^= 1u;
    }
    return dr_gain24(output, gain);
}
