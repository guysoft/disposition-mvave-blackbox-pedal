/* SPDX-License-Identifier: GPL-3.0-only */
#include "granular.h"
#include <math.h>
#include <string.h>

static float bounded(float value, float low, float high, float fallback)
{
    if (!isfinite(value)) return fallback;
    return fmaxf(low, fminf(high, value));
}

static float wrap(float position, uint32_t count)
{
    position = fmodf(position, (float)count);
    return position < 0 ? position + (float)count : position;
}

void dp_init(dp_engine *engine)
{
    memset(engine, 0, sizeof(*engine));
    engine->rng = 0x4453504eu;
    dp_set_params(engine, (dp_params){0.55f, 100, 100, 25, 1, 0.15f, 0.8f});
}

void dp_set_params(dp_engine *engine, dp_params p)
{
    p.position = bounded(p.position, 0, 1, 0.5f);
    p.spray_ms = bounded(p.spray_ms, 0, 1000, 0);
    p.size_ms = bounded(p.size_ms, 10, 500, 100);
    p.density = bounded(p.density, 1, 100, 25);
    p.rate = bounded(p.rate, -4, 4, 1);
    p.scan = bounded(p.scan, -2, 2, 0);
    p.mix = bounded(p.mix, 0, 1, 0.8f);
    engine->params = p;
}

void dp_freeze(dp_engine *engine, int frozen)
{
    engine->frozen = frozen != 0;
}

float dp_grain_envelope(const dp_grain *grain)
{
    if (!grain->active || grain->duration < 2) return 0;
    return 0.5f - 0.5f * cosf(6.28318530718f * (float)grain->age /
                             (float)(grain->duration - 1u));
}

static void birth(dp_engine *engine)
{
    uint32_t i;
    for (i = 0; i < DP_MAX_GRAINS; i++) {
        dp_grain *g = &engine->grains[i];
        if (!g->active) {
            engine->rng ^= engine->rng << 13;
            engine->rng ^= engine->rng >> 17;
            engine->rng ^= engine->rng << 5;
            float jitter = (float)(engine->rng & 0xffffu) / 32767.5f - 1;
            *g = (dp_grain){
                .id = ++engine->next_id,
                .duration = (uint32_t)(engine->params.size_ms * DP_SAMPLE_RATE / 1000),
                .position = wrap(engine->params.position * engine->valid +
                    jitter * engine->params.spray_ms * DP_SAMPLE_RATE / 1000,
                    engine->valid),
                .rate = engine->params.rate,
                .active = 1
            };
            return;
        }
    }
    engine->dropped++;
}

float dp_process(dp_engine *engine, float input)
{
    input = bounded(input, -1, 1, 0);
    if (!engine->frozen) {
        engine->buffer[engine->write] = (int16_t)lrintf(input * 32767);
        engine->write = (engine->write + 1u) % DP_BUFFER_FRAMES;
        if (engine->valid < DP_BUFFER_FRAMES) engine->valid++;
    }
    if (!engine->valid) return input * (1 - engine->params.mix);

    if (engine->next_birth <= 0) {
        birth(engine);
        engine->next_birth += (double)DP_SAMPLE_RATE / engine->params.density;
    }
    engine->next_birth -= 1;

    float wet = 0;
    for (uint32_t i = 0; i < DP_MAX_GRAINS; i++) {
        dp_grain *g = &engine->grains[i];
        if (!g->active) continue;
        g->position = wrap(g->position, engine->valid);
        uint32_t a = (uint32_t)g->position;
        uint32_t b = (a + 1u) % engine->valid;
        float fraction = g->position - a;
        float sample = ((1 - fraction) * engine->buffer[a] +
                        fraction * engine->buffer[b]) / 32768;
        wet += sample * dp_grain_envelope(g);
        g->position = wrap(g->position + g->rate, engine->valid);
        if (++g->age >= g->duration) g->active = 0;
    }
    /* Fixed headroom at high overlap. Not an automatic output gain control. */
    wet *= 0.12f;
    engine->params.position = wrap(engine->params.position * engine->valid +
                                    engine->params.scan, engine->valid) / engine->valid;
    float out = input * (1 - engine->params.mix) + wet * engine->params.mix;
    return bounded(out, -1, 1, 0);
}

void dp_waveform(const dp_engine *engine, float peaks[DP_WAVE_BINS])
{
    memset(peaks, 0, DP_WAVE_BINS * sizeof(*peaks));
    for (uint32_t i = 0; i < engine->valid; i++) {
        uint32_t bin = (uint32_t)((uint64_t)i * DP_WAVE_BINS / engine->valid);
        float value = fabsf(engine->buffer[i] / 32768.0f);
        if (value > peaks[bin]) peaks[bin] = value;
    }
}
