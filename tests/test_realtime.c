/* SPDX-License-Identifier: GPL-3.0-only */
#include "realtime.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static dr_engine engine, same;

static void delay_impulse(int32_t time, int32_t feedback, int32_t clock)
{
    dr_init(&engine);
    dr_params p = engine.params;
    p.wet_mode = DR_WET_DELAY;
    p.mix = 32767;
    p.delay_ms = time; p.feedback = feedback; p.clock_milli = clock;
    dr_configure(&engine, p);
    uint32_t spacing = (uint32_t)time * DR_RATE / (uint32_t)clock;
    int32_t repeat = 12000;
    for (uint32_t i = 0; i <= 3 * spacing; i++) {
        int32_t expected = 0;
        if (i && i % spacing == 0) {
            expected = repeat * 32767 / 32768;
            repeat = repeat * feedback / 32768;
        }
        assert(dr_process(&engine, i == 0 ? 12000 : 0) == expected);
        assert(engine.memory[i & DR_MASK] == expected);
    }
    assert(engine.comb_write[0] == 0 && engine.delay_write == 0);
}

static void test_delay(void)
{
    delay_impulse(20, 0, 1000);
    delay_impulse(130, 16384, 2000);
    delay_impulse(360, 32768, 500);

    dr_params p = engine.params;
    uint32_t old = engine.delay_length;
    p.delay_ms = 200;
    dr_configure(&engine, p);
    uint32_t next = engine.delay_target;
    engine.wet_delay_line[(engine.wet_delay_write - old) & 16383u] = -12000;
    engine.wet_delay_line[(engine.wet_delay_write - next) & 16383u] = 12000;
    int16_t out = dr_process(&engine, 0);
    assert(out < -11000 && out > -12000);
    assert(engine.delay_length == old && engine.delay_next == next && engine.delay_fade);
    p.delay_ms = 100;
    dr_configure(&engine, p);
    uint32_t remain = engine.delay_fade;
    while (remain--) dr_process(&engine, 0);
    assert(engine.delay_length == next && !engine.delay_fade);
    dr_process(&engine, 0);
    assert(engine.delay_next == engine.delay_target && engine.delay_fade);

    p.bypass = 1;
    dr_configure(&engine, p);
    uint32_t write = engine.write;
    assert(dr_process(&engine, -3000) == -3000 && engine.memory[write] == -3000);
    p.frozen = 1;
    dr_configure(&engine, p);
    write = engine.write;
    dr_process(&engine, 3000);
    assert(engine.write == write);
    p.wet_mode = DR_WET_BASELINE;
    dr_configure(&engine, p);
    p.wet_mode = DR_WET_DELAY;
    dr_configure(&engine, p);
    assert(!engine.delay_filled && !engine.delay_fade && engine.delay_length == engine.delay_target);
}

int main(void)
{
    assert(dr_rj24(0x00800000u) == -8388608);
    assert(dr_rj24(0xff7fffffu) == 8388607);
    assert(dr_rj24(0xffffffffu) == -1);
    assert(dr_sat(-99999) == -32768 && dr_sat(99999) == 32767);
    assert(dr_gain24(-8388608, 16384) == -4194304);
    assert(dr_gain24(8388607, 16384) == 4194303);
    assert(dr_gain24(257, 16384) == 128); /* do not quantize bypass to PCM16 */
    assert(dr_gain24(-257, 0) == 0);
    assert(dr_gain24(8388607, 99999) == 4194303);
    dr_init(&engine);
    dr_params p = engine.params;
    p.bypass = 1;
    dr_configure(&engine, p);
    for (uint32_t i = 0; i < DR_CAPACITY + 1u; i++)
        assert(dr_process(&engine, 1000) == 1000);
    assert(engine.valid == DR_CAPACITY && engine.write == 1);
    memcpy(&same, &engine, sizeof(engine));
    p.frozen = 1; p.bypass = 0; p.rate_q16 = -131072; p.clock_milli = 2000;
    p.size_ms = 350; p.density = 60; p.mix = 32767; p.scan_milli = -1000;
    dr_configure(&engine, p);
    uint32_t nonzero = 0;
    for (uint32_t i = 0; i < DR_RATE * 3u; i++) {
        if (dr_process(&engine, 0)) nonzero++;
        for (uint32_t k = 0; k < DR_GRAINS; k++) {
            dr_grain *g = &engine.grains[k];
            assert(g->phase <= DR_PHASE_MASK);
            assert(dr_envelope(g) <= 32767);
        }
    }
    assert(nonzero && engine.rejected);
    assert(engine.write == same.write);
    assert(!memcmp(engine.memory, same.memory, sizeof(engine.memory)));
    dr_init(&engine); dr_init(&same);
    for (uint32_t i = 0; i < DR_RATE * 2u; i++) {
        int16_t input = (int16_t)(i * 237u);
        assert(dr_process(&engine, input) == dr_process(&same, input));
    }
    p.size_ms = -100; p.density = 9999; p.rate_q16 = -999999;
    p.clock_milli = 0; p.scan_milli = -9999;
    dr_configure(&engine, p);
    assert(engine.params.size_ms == 15 && engine.params.density == 60);
    assert(engine.params.clock_milli == 500 && engine.params.scan_milli == -1000);
    dr_audio path = {0};
    dr_init(&engine);
    for (uint32_t i = 0; i < 1000; i++) {
        int32_t input = (int32_t)i * 10000 - 5000000;
        assert(dr_audio_sample(&path, &engine, input, 16384, 0) == dr_gain24(input, 16384));
    }
    assert(engine.valid == 0);
    for (uint32_t i = 0; i < DR_RATE * 4u; i++)
        dr_audio_sample(&path, &engine, i % 2 ? -8388608 : 8388607, 16384, 1);
    assert(engine.valid == DR_CAPACITY);
    /* Shared clock retimes grains already sounding, not only future births. */
    uint32_t active = DR_GRAINS;
    for (uint32_t k = 0; k < DR_GRAINS; k++)
        if (engine.grains[k].age < engine.grains[k].duration) { active = k; break; }
    assert(active < DR_GRAINS);
    dr_grain before = engine.grains[active];
    p = engine.params; p.clock_milli = 500;
    dr_configure(&engine, p);
    assert(engine.grains[active].step == before.step / 2);
    assert(engine.grains[active].duration == before.duration * 2);
    test_delay();
    puts("Delay: impulse timing, feedback, fixed-tap transitions, capture, bypass PASS");
    puts("Realtime DSP: RJ24, saturation, bypass, wrap, freeze, reverse, bounded voices, determinism PASS");
    printf("Realtime engine storage: %zu bytes\n", sizeof(engine));
    return 0;
}
