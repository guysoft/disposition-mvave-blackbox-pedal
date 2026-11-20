/* SPDX-License-Identifier: GPL-3.0-only */
#include "granular.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static dp_engine a, b;

static void test_empty_and_freeze(void)
{
    dp_init(&a);
    dp_freeze(&a, 1);
    for (uint32_t i = 0; i < 100; i++) assert(dp_process(&a, 0) == 0);
    assert(a.valid == 0 && a.next_id == 0);
    dp_freeze(&a, 0);
    for (uint32_t i = 0; i < DP_BUFFER_FRAMES + 23u; i++) dp_process(&a, 0.25f);
    assert(a.valid == DP_BUFFER_FRAMES && a.write == 23u);
    memcpy(&b, &a, sizeof(a));
    dp_freeze(&a, 1);
    for (uint32_t i = 0; i < 500; i++) dp_process(&a, -0.75f);
    assert(a.write == b.write && a.valid == b.valid);
    assert(!memcmp(a.buffer, b.buffer, sizeof(a.buffer)));
    dp_freeze(&a, 0);
    dp_process(&a, -0.75f);
    assert(a.write == 24u && a.buffer[23] < 0);
}

static void test_envelope(void)
{
    dp_grain g = {.active = 1, .duration = 101};
    assert(dp_grain_envelope(&g) == 0);
    g.age = 50;
    assert(fabsf(dp_grain_envelope(&g) - 1) < 0.00001f);
    g.age = 100;
    assert(fabsf(dp_grain_envelope(&g)) < 0.00001f);
    g.active = 0;
    assert(dp_grain_envelope(&g) == 0);
}

static void test_determinism_and_bounds(void)
{
    dp_init(&a); dp_init(&b);
    dp_params p = {0.95f, 1000, 500, 100, -4, -2, 1};
    dp_set_params(&a, p); dp_set_params(&b, p);
    for (uint32_t i = 0; i < DP_SAMPLE_RATE * 8u; i++) {
        float in = sinf((float)i * 0.13f) * 0.5f;
        if (i == DP_BUFFER_FRAMES) { dp_freeze(&a, 1); dp_freeze(&b, 1); }
        float x = dp_process(&a, in), y = dp_process(&b, in);
        assert(x == y && isfinite(x) && fabsf(x) <= 1);
        assert(a.params.position >= 0 && a.params.position < 1);
        for (uint32_t j = 0; j < DP_MAX_GRAINS; j++) {
            dp_grain *g = &a.grains[j];
            if (g->active) {
                assert(g->position >= 0 && g->position < a.valid);
                assert(g->age < g->duration);
                assert(g->rate == -4);
            }
        }
    }
    assert(a.dropped > 0); /* Saturation is bounded and reported. */
}

static void test_invalid_params_and_input(void)
{
    dp_init(&a);
    dp_set_params(&a, (dp_params){NAN, INFINITY, -100, 0, -INFINITY, NAN, 99});
    assert(a.params.position == 0.5f && a.params.size_ms == 10);
    assert(a.params.density == 1 && a.params.rate == 1 && a.params.mix == 1);
    for (uint32_t i = 0; i < 10000; i++) {
        float out = dp_process(&a, i % 2 ? NAN : INFINITY);
        assert(isfinite(out) && out == 0);
    }
}

static void test_dry_and_waveform(void)
{
    dp_init(&a);
    float peaks[DP_WAVE_BINS];
    dp_waveform(&a, peaks);
    for (uint32_t i = 0; i < DP_WAVE_BINS; i++) assert(peaks[i] == 0);
    dp_params p = a.params; p.mix = 0;
    dp_set_params(&a, p);
    assert(dp_process(&a, 0.3f) == 0.3f);
    for (uint32_t i = 1; i < DP_BUFFER_FRAMES; i++) dp_process(&a, -0.5f);
    dp_waveform(&a, peaks);
    for (uint32_t i = 0; i < DP_WAVE_BINS; i++)
        assert(peaks[i] > 0.49f && peaks[i] < 0.51f);
}

int main(void)
{
    test_empty_and_freeze();
    test_envelope();
    test_determinism_and_bounds();
    test_invalid_params_and_input();
    test_dry_and_waveform();
    printf("5 granular engine checks passed; engine storage: %zu bytes\n", sizeof(a));
    return 0;
}
