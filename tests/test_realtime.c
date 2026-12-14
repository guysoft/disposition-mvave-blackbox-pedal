/* SPDX-License-Identifier: GPL-3.0-only */
#include "realtime.h"
#include "../firmware/target/usb_audio.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static dr_engine engine, same;
static int32_t held_wet[8192];

static void test_wet_freeze(void)
{
    for (uint32_t mode = DR_WET_DELAY; mode < DR_WET_MODES; mode++) {
        dr_init(&engine);
        dr_params p = engine.params;
        p.wet_mode = mode;
        p.delay_ms = p.slip_ms = 70;
        p.feedback = p.reverb = 0;
        p.slip_pitch = 0;
        p.loop_mode = DR_LOOP_TAPE;
        dr_configure(&engine, p);
        for (uint32_t i = 0; i < 50000; i++)
            dr_process(&engine, (int16_t)(5000 * sin(i * 0.11) + (i % 807 < 13 ? 8000 : 0)));
        same = engine;
        p.wet_frozen = 1;
        dr_configure(&engine, p);
        dr_configure(&same, p);
        for (unsigned i = 0; i < 9000; i++) {
            dr_process(&engine, 0);
            dr_process(&same, i % 2 ? 25000 : -15000);
            assert(engine.wet_last == same.wet_last); /* post-hold input never enters the Wet return */
        }
        uint32_t period = mode == DR_WET_DELAY ? engine.delay_length : engine.reverb_hold_length;
        /* The Slip head restarts one crossfade early, independently of history. */
        if (mode == DR_WET_SLIP) {
            while (engine.slip_next) dr_process(&engine, 0);
            dr_process(&engine, 0);
            period = engine.slip_next + 1u;
        }
        assert(period && period <= sizeof(held_wet) / sizeof(*held_wet));
        double energy = 0;
        for (uint32_t i = 0; i < period; i++) {
            dr_process(&engine, 0);
            held_wet[i] = engine.wet_last;
            energy += (double)engine.wet_last * engine.wet_last;
        }
        assert(energy > 10000);
        for (uint32_t i = 0; i < 5u * period; i++) {
            dr_process(&engine, 0);
            assert(engine.wet_last == held_wet[i % period]);
        }
        if (mode == DR_WET_SLIP) {
            uint32_t write = engine.slip_write;
            p.slip_pitch = -13;
            dr_configure(&engine, p);
            for (uint32_t i = 0; i < period * 3u; i++) dr_process(&engine, 12345);
            assert(engine.slip_write == write);
            assert(engine.slip_voices[0].step == -131072 && engine.slip_voices[1].step == -131072);
            assert(!memcmp(engine.wet_history, same.wet_history, sizeof(engine.wet_history)));
        }
        if (mode == DR_WET_REVERB) {
            p.reverb = 24576;
            dr_configure(&engine, p);
            for (uint32_t i = 0; i < DR_RATE * 20u; i++) dr_process(&engine, 0);
            p.reverb = 0;
            dr_configure(&engine, p);
            for (uint32_t i = 0; i < 3u * period; i++) dr_process(&engine, 0);
            double smeared = 0, delta = 0;
            for (uint32_t i = 0; i < period; i++) {
                dr_process(&engine, 0);
                smeared += (double)engine.wet_last * engine.wet_last;
                int32_t error = engine.wet_last - held_wet[(i + DR_RATE * 20u) % period];
                delta += (double)error * error;
            }
            assert(smeared > energy * 0.65 && smeared < energy * 1.35);
            assert(delta > energy / 4);
        }
        p.wet_frozen = 0;
        dr_configure(&engine, p);
        for (unsigned i = 0; i < 20000; i++) dr_process(&engine, 11700);
        assert(!engine.wet_was_frozen && !engine.wet_fade);
    }
}

static void test_usb_input_to_loop(void)
{
    assert(dp_usb_input(456789, 0, 0) == 456789);
    assert(dp_usb_input(0, 1234, -1234) == 0);
    assert(dp_usb_input(840000, -400000, 600000) == 940000);
    assert(dp_usb_input(8388607, 8388607, 8388607) == 8388607);
    assert(dp_usb_input(-8388608, -8388608, -8388608) == -8388608);
    dr_init(&engine);
    dr_audio audio = {0};
    dr_params p = engine.params;
    p.shared_clock = p.wet_off = 1;
    p.loop_mode = DR_LOOP_TAPE;
    dr_configure(&engine, p);
    for (uint32_t i = 0; i < DR_CODEC_RATE / 4; i++)
        dr_audio_frame(&audio, &engine, dp_usb_input(0, 4096 * 256, 2048 * 256), 32768, 1);
    assert(engine.valid && engine.memory[0] == 3072);
    p.frozen = 1;
    dr_configure(&engine, p);
    dr_frame output = {0};
    for (uint32_t i = 0; i < 1024; i++)
        output = dr_audio_frame(&audio, &engine, 0, 32768, 1);
    assert(output.left > 0 && output.left == output.right);
}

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
    engine.wet_history[(engine.wet_delay_write - old) & 16383u] = -12000;
    engine.wet_history[(engine.wet_delay_write - next) & 16383u] = 12000;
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

static void slip_ramp(int32_t pitch, int32_t rate, int32_t advance)
{
    dr_init(&engine);
    dr_params p = engine.params;
    p.wet_mode = DR_WET_SLIP;
    p.mix = 32767;
    p.slip_ms = 20;
    p.slip_pitch = pitch;
    dr_configure(&engine, p);
    uint32_t length = 20u * DR_RATE / 1000;
    for (uint32_t i = 0; i + 1 < length; i++)
        assert(dr_process(&engine, (int16_t)(1000 + i * 16)) == 0);
    assert(dr_process(&engine, (int16_t)(1000 + (length - 1u) * 16)) == 0);
    assert(engine.slip_voices[0].step == rate);
    /* The start fade has settled by sample 50; the captured ramp exposes
     * direction and sample spacing directly, independent of any FFT. */
    for (uint32_t i = 1; i < 50; i++) dr_process(&engine, 0);
    int16_t first = dr_process(&engine, 0);
    int16_t second = dr_process(&engine, 0);
    assert(first > 0 && second - first == advance);
    assert(engine.memory[engine.write - 1u] == second);
}

static void test_slip(void)
{
    slip_ramp(0, 65536, 16);
    slip_ramp(-1, -65536, -16);
    slip_ramp(7, 98193, 24);
    slip_ramp(-13, -131072, -32);
    dr_params p = engine.params;
    p.slip_ms = DR_SLIP_MAX_MS; p.slip_pitch = -1; p.clock_milli = 500;
    dr_configure(&engine, p);
    for (uint32_t i = 0; i < 3u * DR_CAPACITY; i++) {
        int16_t out = dr_process(&engine, 12000);
        if (i > 2u * DR_CAPACITY) assert(out == 11999);
    }
    p.wet_mode = DR_WET_DELAY;
    dr_configure(&engine, p);
    assert(dr_process(&engine, 0) == 0);
    p.wet_mode = DR_WET_SLIP;
    dr_configure(&engine, p);
    assert(dr_process(&engine, 0) == 0 && engine.slip_filled == 1u);
    p.bypass = 1;
    dr_configure(&engine, p);
    assert(dr_process(&engine, -2345) == -2345);
    p.frozen = 1;
    dr_configure(&engine, p);
    uint32_t write = engine.write;
    dr_process(&engine, 2345);
    assert(engine.write == write && engine.slip_filled == 3u);
}

static void test_tape(void)
{
    for (uint32_t clock = 0; clock < DR_TAPE_CLOCKS; clock++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.loop_mode = DR_LOOP_TAPE;
        p.tape_clock = (uint8_t)clock;
        p.bypass = 1;
        dr_configure(&engine, p);
        for (uint32_t i = 0; i < DR_CODEC_RATE; i++)
            assert(dr_audio_sample(&path, &engine, -8388608, 16384, 1) == -4194304);
        assert(engine.valid == dr_tape_rates[clock] && engine.tape_tick == 0);
        assert(engine.memory[0] == -32768 && engine.memory[engine.valid - 1u] == -32768);
    }

    dr_init(&engine);
    dr_audio path = {0};
    dr_params p = engine.params;
    p.loop_mode = DR_LOOP_TAPE;
    p.wet_mode = DR_WET_DELAY;
    p.feedback = 0;
    p.tape_clock = 10;
    p.mix = 32767;
    dr_configure(&engine, p);
    /* One second of a 440 Hz square wave at the 64k CLOCK position. */
    for (uint32_t i = 0; i < DR_CODEC_RATE; i++) {
        uint32_t phase = (i * 440u) % DR_CODEC_RATE;
        dr_audio_sample(&path, &engine, phase < DR_CODEC_RATE / 2u ? 1024000 : -1024000, 16384, 1);
    }
    assert(engine.valid == 32000);
    memcpy(&same, &engine, sizeof(engine));
    p.frozen = 1;
    dr_configure(&engine, p);
    assert(!engine.tape_mixed && engine.tape_capture_clock == 10);
    for (uint32_t pass = 0; pass < 3; pass++) {
        p.tape_clock = pass == 1 ? 8 : 10;
        dr_configure(&engine, p);
        /* Run one whole cycle to flush delay. Then measure a loop period. */
        uint32_t frames = DR_CODEC_RATE * (pass == 1 ? 2u : 1u);
        int32_t previous = 0;
        for (uint32_t i = 0; i < frames; i++) previous = dr_audio_sample(&path, &engine, 0, 16384, 1);
        assert(engine.tape_phase == 0);
        uint32_t rises = 0;
        for (uint32_t i = 0; i < frames; i++) {
            int32_t out = dr_audio_sample(&path, &engine, 0, 16384, 1);
            if (out >= 0 && previous < 0) rises++;
            previous = out;
        }
        assert(rises == 440 && engine.tape_phase == 0);
        assert(!memcmp(engine.memory, same.memory, sizeof(engine.memory)));
    }
    p.tape_length = 50;
    p.tape_speed = 2;
    dr_configure(&engine, p);
    assert(engine.tape_span == 16000u * DR_CODEC_RATE);
    dr_audio_sample(&path, &engine, 0, 16384, 1);
    assert(engine.tape_phase == engine.tape_span - 32000);
    p.frozen = 0;
    p.tape_clock = 0;
    dr_configure(&engine, p);
    while (engine.tape_level) dr_audio_sample(&path, &engine, 0, 0, 1);
    dr_configure(&engine, p);
    assert(engine.valid == 32000 && engine.tape_fresh == 0);
    for (uint32_t i = 0; i < DR_CODEC_RATE; i++) dr_audio_sample(&path, &engine, 0, 0, 1);
    assert(engine.valid == DR_CAPACITY && engine.write == (33000u & DR_MASK) && engine.tape_fresh == 1000);
    p.frozen = 1;
    dr_configure(&engine, p);
    assert(engine.tape_mixed);
    p.loop_mode = DR_LOOP_GRAINS;
    dr_configure(&engine, p);
    assert(engine.params.loop_mode == DR_LOOP_TAPE);
}

static void test_shared_clock(void)
{
    for (uint32_t clock = 0; clock < DR_TAPE_CLOCKS; clock++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.shared_clock = p.bypass = 1;
        p.tape_clock = (uint8_t)clock;
        dr_configure(&engine, p);
        for (uint32_t i = 0; i < DR_CODEC_RATE; i++)
            assert(dr_audio_sample(&path, &engine, -8388608, 16384, 1) == -4194304);
        assert(engine.valid == dr_tape_rates[clock]);
        assert(engine.space_age == (engine.valid < 16384 ? engine.valid : 16384));
        assert(engine.memory[0] == -32768 && engine.memory[engine.valid - 1u] == -32768);
    }
    dr_init(&engine);
    dr_audio path = {0};
    dr_params p = engine.params;
    p.shared_clock = 1;
    p.loop_mode = DR_LOOP_TAPE;
    p.mix = 32767;
    p.wet_mode = DR_WET_DELAY;
    p.feedback = 0;
    p.delay_ms = 100;
    dr_configure(&engine, p);
    while (!engine.delay_filled) dr_audio_sample(&path, &engine, 4096000, 16384, 1);
    assert(engine.delay_length == 1600 && engine.wet_history[0] > 0);
    p.tape_clock = 6; /* 32K → 16K after the impulse is already in the line. */
    dr_configure(&engine, p);
    assert(engine.delay_target == 1600 && engine.delay_filled == 1 && !engine.delay_fade);
    assert(engine.valid == 0 && engine.write == 0);
    uint32_t frames = 0;
    while (frames < DR_CODEC_RATE && !dr_audio_sample(&path, &engine, 0, 16384, 1)) frames++;
    assert(frames > DR_CODEC_RATE * 199u / 1000u && frames < DR_CODEC_RATE * 201u / 1000u);
    dr_audio_sample(&path, &engine, 0, 16384, 1);
    int echo_printed = 0;
    for (unsigned i = 1598; i < engine.valid; i++) echo_printed |= engine.memory[i] > 0;
    assert(echo_printed);
    assert(engine.memory[0] == 0);
    p.delay_ms = 120;
    dr_configure(&engine, p);
    assert(engine.delay_target == 1920 && engine.delay_length == 1600);
    while (!engine.delay_fade) dr_audio_sample(&path, &engine, 0, 16384, 1);
    uint32_t before = engine.valid;
    p.loop_mode = DR_LOOP_GRAINS;
    dr_configure(&engine, p);
    assert(engine.valid == before); /* shared PCM works in either loop engine */
    p.frozen = 1;
    dr_configure(&engine, p);
    p.tape_clock = 8;
    p.shared_clock = 0;
    dr_configure(&engine, p);
    assert(engine.valid == before && engine.params.shared_clock);
    p.shared_clock = 1;
    p.frozen = 0;
    p.wet_mode = DR_WET_SLIP;
    dr_configure(&engine, p);
    for (uint32_t i = 0; i < DR_CODEC_RATE / 8; i++) dr_audio_sample(&path, &engine, 100000, 0, 1);
    before = engine.slip_filled;
    assert(before > 1280);
    p.tape_clock = 6;
    dr_configure(&engine, p);
    assert(engine.slip_filled == before);
    for (uint32_t i = 0; i < DR_CODEC_RATE; i++) dr_audio_sample(&path, &engine, 0, 0, 1);
    assert(engine.slip_filled == before + 8000);
}

static void test_shared_grains(void)
{
    for (uint32_t clock = 0; clock < DR_TAPE_CLOCKS; clock++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.shared_clock = 1;
        p.mix = 32767; p.delay = p.reverb = 0;
        p.density = 4;
        p.tape_clock = (uint8_t)clock;
        dr_configure(&engine, p);
        int heard = 0;
        for (uint32_t i = 0; i < DR_CODEC_RATE; i++)
            heard |= dr_audio_sample(&path, &engine, 8000 * 256, 16384, 1) != 0;
        /* One immediate grain, then four scheduled births including t=1 s. */
        assert(heard && engine.serial == 5 && engine.valid == dr_tape_rates[clock]);
        assert(engine.grains[0].duration == p.size_ms * dr_tape_rates[clock] / 1000u);
        assert(engine.memory[0] == 8000 && engine.memory[engine.valid - 1u] == 8000);
    }

    /* A sounding grain keeps its sample step. At half clock it advances
     * half as far per second, without touching any of the captured PCM. */
    dr_init(&engine);
    dr_audio path = {0};
    dr_params p = engine.params;
    p.shared_clock = 1;
    p.tape_clock = 10;
    dr_configure(&engine, p);
    for (uint32_t i = 0; i < DR_CODEC_RATE; i++) dr_audio_sample(&path, &engine, 100000, 0, 1);
    p.frozen = 1;
    dr_configure(&engine, p);
    memcpy(same.memory, engine.memory, sizeof(engine.memory));
    engine.grains[0] = (dr_grain){.duration = 10000, .step = 65536};
    for (uint32_t i = 0; i < DR_CODEC_RATE / 10; i++)
        dr_audio_sample(&path, &engine, 0, 0, 1);
    uint32_t fast = engine.grains[0].age;
    p.tape_clock = 8;
    dr_configure(&engine, p);
    for (uint32_t i = 0; i < DR_CODEC_RATE / 10; i++)
        dr_audio_sample(&path, &engine, 0, 0, 1);
    uint32_t slow = engine.grains[0].age - fast;
    assert(fast >= 3199 && fast <= 3200 && slow >= 1599 && slow <= 1600);
    assert(engine.grains[0].phase == (fast + slow) * 65536u);
    assert(!memcmp(engine.memory, same.memory, sizeof(engine.memory)));
    p.frozen = 0;
    dr_configure(&engine, p);
    assert(!engine.valid && !engine.tape_fresh);
}

static void test_capture_switch(void)
{
    for (uint32_t shared = 0; shared <= 1; shared++) {
        uint32_t clocks = shared ? DR_TAPE_CLOCKS : 3;
        for (uint32_t clock = 0; clock < clocks; clock++) {
            dr_init(&engine);
            dr_audio path = {0};
            dr_params p = engine.params;
            p.shared_clock = (uint8_t)shared;
            p.tape_clock = shared ? (uint8_t)clock : DR_TAPE_CLOCK_DEFAULT;
            p.clock_milli = shared ? 1000 : 500 << clock;
            p.loop_mode = DR_LOOP_TAPE;
            p.mix = 32767;
            p.wet_off = (uint8_t)shared; /* Record a clean ramp fixture in Shared. */
            p.delay = p.reverb = 0;
            dr_configure(&engine, p);
            for (uint32_t i = 0; i < DR_CODEC_RATE / 4u; i++) {
                int32_t out = dr_audio_sample(&path, &engine, 4096000, 16384, 1);
                if (!shared) assert(!out);
            }
            assert(engine.valid);
            uint32_t write = engine.write;
            int32_t previous = 0;
            for (uint32_t edge = 0; edge < 4u; edge++) {
                p.frozen = !(edge & 1u);
                dr_configure(&engine, p);
                /* Reverse a partially completed ramp, then hold and release. */
                uint32_t frames = edge < 2u ? 96u : 256u;
                for (uint32_t i = 0; i < frames; i++) {
                    dr_configure(&engine, p); /* same request across audio blocks */
                    int32_t out = dr_audio_sample(&path, &engine, 0, 16384, 1);
                    int32_t delta = out - previous;
                    assert(delta >= -8192 && delta <= 8192);
                    previous = out;
                    if (p.frozen || engine.tape_level) assert(engine.write == write);
                }
                if (edge == 2u) assert(previous > 2000000);
            }
            assert(!previous && !engine.tape_level);
            dr_configure(&engine, p);
            assert(!engine.params.frozen);
        }
    }

    /* A live Grains capture should not flatten the waveform on either edge. */
    dr_init(&engine);
    dr_audio path = {0};
    dr_params p = engine.params;
    p.shared_clock = 1;
    p.mix = 0;
    p.delay = p.reverb = 0;
    dr_configure(&engine, p);
    for (uint32_t i = 0; i < 2048; i++) {
        if (i == 1024 || i == 1536) {
            p.frozen ^= 1u;
            dr_configure(&engine, p);
        }
        int32_t input = i & 1u ? 1048576 : -1048576;
        assert(dr_audio_sample(&path, &engine, input, 16384, 1) ==
               dr_gain24(input / 32768 * 32767, 16384));
    }
}

static void test_wet_switch_and_cycles(void)
{
    for (uint32_t shared = 0; shared <= 1; shared++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.shared_clock = (uint8_t)shared;
        p.loop_mode = DR_LOOP_TAPE;
        p.wet_mode = DR_WET_DELAY;
        p.wet_off = 1;
        p.mix = 32767;
        dr_configure(&engine, p);
        for (uint32_t i = 0; i < 3u * DR_CODEC_RATE; i++)
            dr_audio_sample(&path, &engine, 4096000, 16384, 1);
        assert(engine.loop_cycles == 1u && engine.valid == DR_CAPACITY);
        assert(dr_audio_sample(&path, &engine, 4096000, 16384, 1) > 2000000);
        p.frozen = 1;
        dr_configure(&engine, p);
        uint32_t write = engine.write;
        for (uint32_t i = 0; i < 3u * DR_CODEC_RATE; i++)
            dr_audio_sample(&path, &engine, 0, 16384, 1);
        assert(engine.loop_cycles == 2u && engine.write == write);
        assert(dr_audio_sample(&path, &engine, 0, 16384, 1) > 2000000);
        p.wet_off = 0;
        dr_configure(&engine, p);
        assert(engine.params.frozen && engine.write == write);
    }
}

static void test_tape_routing(void)
{
    for (uint8_t route = DR_ROUTE_INPUT; route < DR_ROUTES; route++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.shared_clock = 1;
        p.loop_mode = DR_LOOP_TAPE;
        p.wet_mode = DR_WET_DELAY;
        p.delay_ms = DR_DELAY_MIN_MS;
        p.feedback = 0;
        p.mix = 32767;
        p.routing = route;
        p.wet_off = 1; /* Seed a known clean loop for the routing check. */
        dr_configure(&engine, p);
        for (uint32_t i = 0; i < DR_CODEC_RATE / 10; i++)
            dr_audio_sample(&path, &engine, 4096 * 256, 16384, 1);
        assert(engine.memory[0] == 4096 && engine.memory[engine.valid - 1u] == 4096);
        p.frozen = 1;
        p.wet_off = 0;
        dr_configure(&engine, p);
        int32_t out = 0;
        for (uint32_t i = 0; i < DR_CODEC_RATE / 10; i++)
            out = dr_audio_sample(&path, &engine, 8192 * 256, 16384, 1);
        int32_t feed = route == DR_ROUTE_LOOP ? 4096 : route == DR_ROUTE_BOTH ? 12288 : 8192;
        assert(engine.wet_history[(engine.wet_delay_write - 1u) & 16383u] == feed);
        assert(out == dr_gain24(12287 * 256 - (route == DR_ROUTE_LOOP ? 64 : 0), 16384));
        /* On Loop-only, a new note appears immediately at full dry gain,
         * and never enters the Delay line. */
        if (route == DR_ROUTE_LOOP) {
            int32_t changed = dr_audio_sample(&path, &engine, 4096 * 256, 16384, 1);
            assert(out - changed == dr_gain24(4096 * 256 - 32, 16384));
        }
        p.mix = 0;
        dr_configure(&engine, p);
        assert(dr_audio_sample(&path, &engine, 8192 * 256, 16384, 1) ==
               dr_gain24(8192 * 256 - 64, 16384));
        p.mix = 32767;
        p.wet_off = 1;
        dr_configure(&engine, p);
        for (uint32_t i = 0; i < DR_CODEC_RATE / 10; i++)
            out = dr_audio_sample(&path, &engine, 0, 16384, 1);
        assert(out == dr_gain24(4095 * 256, 16384) && engine.params.frozen);
    }
}

static void test_tape_overdub(void)
{
    for (unsigned speed = 0; speed < DR_TAPE_SPEEDS; speed++) {
        dr_init(&engine);
        dr_params p = engine.params;
        p.shared_clock = 1;
        p.loop_mode = DR_LOOP_TAPE;
        p.tape_speed = speed;
        p.wet_off = 1;
        dr_configure(&engine, p);
        dr_audio path = {0};
        for (unsigned i = 0; i < 256; i++) dr_audio_sample(&path, &engine, 0, 32768, 1);
        p.frozen = 1;
        p.overdub = 1;
        dr_configure(&engine, p);
        uint32_t valid = engine.valid, write = engine.write;
        for (unsigned i = 0; i < 4096; i++)
            dr_audio_sample(&path, &engine, 512000, 32768, 1);
        for (unsigned i = 0; i < valid; i++) assert(engine.memory[i] > 500 && engine.memory[i] <= 8000);
        p.overdub = 0;
        dr_configure(&engine, p);
        uint32_t sum = 0;
        for (unsigned i = 0; i < valid; i++) sum += (uint32_t)engine.memory[i];
        int heard = 0;
        for (unsigned i = 0; i < 4096; i++)
            heard |= dr_audio_sample(&path, &engine, 0, 32768, 1) != 0;
        for (unsigned i = 0; i < valid; i++) sum -= (uint32_t)engine.memory[i];
        assert(heard && !sum && engine.write == write && engine.valid == valid && engine.params.frozen);
    }
    /* Both routes the loop through the effect, but the effect must never be
     * written back by overdub. Compare against the same run with Wet off. */
    for (unsigned wet = 0; wet < 2; wet++) {
        dr_engine *e = wet ? &engine : &same;
        dr_init(e);
        dr_audio path = {0};
        dr_params p = e->params;
        p.shared_clock = 1;
        p.loop_mode = DR_LOOP_TAPE;
        p.routing = DR_ROUTE_BOTH;
        p.wet_mode = DR_WET_REVERB;
        p.reverb = 24576;
        p.wet_off = 1;
        dr_configure(e, p);
        for (unsigned i = 0; i < DR_CODEC_RATE / 4u; i++)
            dr_audio_sample(&path, e, i < 2048 ? 4096 * 256 : 0, 32768, 1);
        p.frozen = p.overdub = 1;
        p.wet_off = !wet;
        dr_configure(e, p);
        for (unsigned i = 0; i < DR_CODEC_RATE; i++)
            dr_audio_sample(&path, e, i < 2048 ? 2048 * 256 : 0, 32768, 1);
    }
    assert(engine.valid == same.valid && engine.write == same.write);
    assert(!memcmp(engine.memory, same.memory, engine.valid * sizeof(engine.memory[0])));
}

static void test_stretch_overdub(void)
{
    for (unsigned wet = 0; wet < 2; wet++) {
        dr_engine *e = wet ? &same : &engine;
        dr_init(e);
        dr_audio path = {0};
        dr_params p = e->params;
        p.shared_clock = p.wet_off = 1;
        p.loop_mode = DR_LOOP_STRETCH;
        p.loop_modify = 1;
        p.wet_mode = DR_WET_REVERB;
        p.routing = DR_ROUTE_BOTH;
        dr_configure(e, p);
        for (unsigned i = 0; i < DR_CODEC_RATE; i++)
            dr_audio_sample(&path, e, 4096 * 256, 32768, 1);
        uint32_t valid = e->valid, write = e->write;
        p.frozen = 1;
        dr_configure(e, p);
        for (unsigned i = 0; i < DR_CODEC_RATE / 4u; i++)
            dr_audio_sample(&path, e, 0, 32768, 1);
        p.tape_clock -= 2; /* Half rate. The old capture stays put. */
        p.overdub = 1;
        p.wet_off = !wet;
        dr_configure(e, p);
        assert(e->params.overdub);
        for (unsigned i = 0; i < DR_CODEC_RATE / 2u; i++) {
            uint32_t rate = dr_tape_rates[p.tape_clock];
            dr_audio_sample(&path, e, 8192 * 256, 32768, 1);
            uint32_t phase = e->tape_phase;
            if (phase % DR_CODEC_RATE + rate >= DR_CODEC_RATE) {
                uint32_t cell = (phase / DR_CODEC_RATE + 1u) % valid;
                assert(e->memory[cell] >= 4096);
            }
        }
        unsigned changed = 0;
        for (unsigned i = 0; i < valid; i++) {
            assert(e->memory[i] >= 4096 && e->memory[i] <= 16384);
            changed += e->memory[i] != 4096;
        }
        assert(changed > 100 && changed <= dr_tape_rates[p.tape_clock] / 2u + 20u);
        p.overdub = 0;
        p.loop_modify = 16;
        dr_configure(e, p);
        uint32_t sum = 0;
        for (unsigned i = 0; i < valid; i++) sum += (uint32_t)e->memory[i];
        for (unsigned i = 0; i < DR_CODEC_RATE; i++)
            dr_audio_sample(&path, e, -8192 * 256, 32768, 1);
        for (unsigned i = 0; i < valid; i++) sum -= (uint32_t)e->memory[i];
        assert(!sum && e->valid == valid && e->write == write && e->params.frozen);
    }
    assert(!memcmp(engine.memory, same.memory, sizeof engine.memory));
}

static uint32_t stretch_pan_half_period(uint8_t clock, int8_t modify)
{
    dr_init(&engine);
    dr_audio audio = {0}, mono = {0};
    dr_params p = engine.params;
    p.shared_clock = p.wet_off = p.miso = p.spread = 1;
    p.wet_mode = DR_WET_REVERB;
    p.loop_mode = DR_LOOP_STRETCH;
    p.tape_clock = clock;
    p.loop_modify = modify;
    p.mix = 16384;
    dr_configure(&engine, p);
    for (unsigned i = 0; i < DR_CODEC_RATE / 4u; i++) {
        dr_frame frame = dr_audio_frame(&audio, &engine, 4096 * 256, 32768, 1);
        assert(frame.left == frame.right);
    }
    p.frozen = 1;
    dr_configure(&engine, p);
    same = engine;
    mono = audio;
    p.spread = 0;
    dr_configure(&same, p);
    uint32_t crossing = 0;
    int32_t previous = 0, widest = 0;
    for (uint32_t i = 0; i < DR_CODEC_RATE * 4u && !crossing; i++) {
        int32_t input = (i & 1u) ? 900 * 256 : -900 * 256;
        dr_frame frame = dr_audio_frame(&audio, &engine, input, 32768, 1);
        dr_frame center = dr_audio_frame(&mono, &same, input, 32768, 1);
        assert(center.left == center.right && frame.left + frame.right == 2 * center.left);
        int32_t side = (frame.left - frame.right) / 2;
        if (side > widest) widest = side;
        if (side < 0) crossing = i;
        assert(abs(side - previous) < 4096);
        previous = side;
    }
    assert(crossing && widest > 4096 * 128);
    assert(!memcmp(engine.memory, same.memory, sizeof engine.memory));

    /* The side bus never feeds overdub or future retrospective capture. */
    p.overdub = p.spread = 1;
    dr_configure(&engine, p);
    p.miso = 0; /* SPREAD without MISO also stays dual mono. */
    dr_configure(&same, p);
    for (unsigned i = 0; i < DR_CODEC_RATE / 8u; i++) {
        dr_audio_frame(&audio, &engine, 2000 * 256, 32768, 1);
        dr_frame frame = dr_audio_frame(&mono, &same, 2000 * 256, 32768, 1);
        assert(frame.left == frame.right);
    }
    assert(!memcmp(engine.memory, same.memory, sizeof engine.memory));
    p.overdub = p.frozen = p.wet_off = 0;
    dr_configure(&same, p);
    p.miso = 1;
    dr_configure(&engine, p);
    for (unsigned i = 0; i < DR_CODEC_RATE / 8u; i++) {
        if (!(i % 128u)) {
            dr_configure(&engine, p);
            dr_params centered = p;
            centered.miso = 0;
            dr_configure(&same, centered);
        }
        dr_frame frame = dr_audio_frame(&audio, &engine, 600 * 256, 32768, 1);
        if (!engine.params.frozen) assert(frame.left == frame.right);
        dr_audio_frame(&mono, &same, 600 * 256, 32768, 1);
    }
    assert(!engine.params.frozen && !same.params.frozen);
    assert(!memcmp(engine.memory, same.memory, sizeof engine.memory));

    /* Input-only Wet keeps the direct loop stereo. When Wet replaces that
     * loop, its mono return stays centered, for BOTH as well as LOOP. */
    p.frozen = 1;
    for (uint8_t route = DR_ROUTE_INPUT; route <= DR_ROUTE_LOOP; route++) {
        p.routing = route;
        dr_configure(&engine, p);
        int distinct = 0;
        for (unsigned i = 0; i < DR_CODEC_RATE / 8u; i++) {
            dr_frame frame = dr_audio_frame(&audio, &engine, 2000 * 256, 32768, 1);
            if (i > 2048u) distinct |= frame.left != frame.right;
        }
        assert(distinct == (route == DR_ROUTE_INPUT));
    }
    p.bypass = 1;
    dr_configure(&engine, p);
    dr_frame frame = dr_audio_frame(&audio, &engine, -123456, 32768, 1);
    assert(frame.left == -123456 && frame.right == -123456);
    return crossing;
}

static void test_stretch_stereo(void)
{
    uint32_t fast = stretch_pan_half_period(10, 16);
    uint32_t lower_clock = stretch_pan_half_period(8, 16);
    uint32_t lower_modify = stretch_pan_half_period(10, 4);
    assert(abs((int32_t)lower_clock - 2 * (int32_t)fast) <= 2);
    assert(abs((int32_t)lower_modify - 2 * (int32_t)fast) <= 2);
    assert(stretch_pan_half_period(10, -4) == lower_modify);
}

static void test_stretch_grains(void)
{
    dr_init(&engine);
    dr_params p = engine.params;
    p.shared_clock = 1;
    p.loop_mode = DR_LOOP_STRETCH;
    p.tape_clock = 5;
    p.slice_length = 25;
    p.mix = 32767;
    p.wet_off = 1;
    dr_configure(&engine, p);
    dr_audio path = {0};
    /* Constant signal finds gain holes at overlaps; use actual capture clock. */
    for (unsigned i = 0; i < DR_CODEC_RATE; i++)
        dr_audio_sample(&path, &engine, 4096 * 256, 32768, 1);
    p.frozen = 1;
    dr_configure(&engine, p);
    uint32_t valid = engine.valid, write = engine.write;
    for (unsigned i = 0; i < 400; i++) dr_audio_sample(&path, &engine, 0, 32768, 1);
    uint32_t span = valid * DR_CODEC_RATE;
    uint32_t head = engine.soft_head, cycles = engine.loop_cycles;
    /* Noon repeats a fixed slice of the requested length. */
    for (unsigned i = 0; i < DR_CODEC_RATE; i++)
        assert(dr_audio_sample(&path, &engine, 0, 32768, 1) == 4095 * 256);
    assert(engine.soft_head == head && engine.loop_cycles > cycles);
    assert(engine.soft_old_head == head && engine.soft_old_age == engine.soft_hop);
    assert(engine.soft_hop == ((valid * 25u + 99u) / 100u) * DR_CODEC_RATE);
    /* Maximum tiles grains end to end: the retiring head ends where the new
     * one begins, so playback is seamless. */
    p.loop_modify = 16;
    dr_configure(&engine, p);
    for (unsigned i = 0; i < DR_CODEC_RATE; i++)
        assert(dr_audio_sample(&path, &engine, 0, 32768, 1) == 4095 * 256);
    /* Reverse walks the grain order backwards while every read moves
     * forward through the capture. */
    p.loop_modify = -16;
    dr_configure(&engine, p);
    cycles = engine.loop_cycles;
    head = engine.soft_head;
    uint32_t hop = engine.soft_hop;
    while (engine.loop_cycles == cycles) dr_audio_sample(&path, &engine, 0, 32768, 1);
    assert(engine.soft_head == (head + span - hop) % span);
    uint32_t phase = engine.tape_phase;
    dr_audio_sample(&path, &engine, 0, 32768, 1);
    dr_audio_sample(&path, &engine, 0, 32768, 1);
    assert((engine.tape_phase + span - phase) % span == 2 * dr_tape_rates[p.tape_clock]);
    assert(engine.params.frozen && engine.valid == valid && engine.write == write);
    for (unsigned i = 0; i < valid; i++) assert(engine.memory[i] == 4096);
}

static void test_stretch_progression(void)
{
    static const struct { int8_t modify; int32_t twelfths; } cases[] = {
        {1, 3}, {6, 6}, {12, 8}, {-1, -3}, {-6, -6}, {-12, -8},
    };
    for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.shared_clock = p.wet_off = 1;
        p.loop_mode = DR_LOOP_STRETCH;
        p.slice_length = 30;
        p.loop_modify = cases[k].modify;
        p.mix = 32767;
        dr_configure(&engine, p);
        for (unsigned i = 0; i < DR_CODEC_RATE; i++)
            dr_audio_sample(&path, &engine, 4096 * 256, 32768, 1);
        p.frozen = 1;
        dr_configure(&engine, p);
        for (unsigned i = 0; i < DR_CODEC_RATE / 2u; i++)
            dr_audio_sample(&path, &engine, 0, 32768, 1);
        uint32_t span = engine.valid * DR_CODEC_RATE;
        uint32_t hop = engine.soft_hop;
        int32_t advance = (int32_t)(hop / 12u) * cases[k].twelfths;
        assert(hop % 12u == 0u);
        assert(engine.stretch_mid_level == 128u);
        uint32_t anchor = engine.soft_head, cycles = engine.loop_cycles;
        unsigned crossed = 0;
        for (unsigned i = 0; i < 4u * DR_CODEC_RATE; i++) {
            assert(dr_audio_sample(&path, &engine, 0, 32768, 1) == 4095 * 256);
            if (engine.loop_cycles == cycles) continue;
            anchor = (uint32_t)(((int32_t)anchor + advance + (int32_t)span) % (int32_t)span);
            assert(engine.soft_head == anchor);
            cycles++;
            crossed++;
        }
        assert(crossed * hop >= span);
    }
}

static void test_stretch_unity(void)
{
    dr_audio path[2] = {0};
    dr_engine *engines[] = {&engine, &same};
    dr_params settings[2];
    for (unsigned k = 0; k < 2; k++) {
        dr_engine *e = engines[k];
        dr_init(e);
        dr_params p = e->params;
        p.shared_clock = 1;
        p.loop_mode = k ? DR_LOOP_STRETCH : DR_LOOP_TAPE;
        p.loop_modify = 16;
        p.slice_length = 7; /* Exercise hops not divisible by 16. */
        p.mix = 32767;
        p.wet_off = 1;
        dr_configure(e, p);
        for (unsigned i = 0; i < DR_CODEC_RATE / 4u; i++) {
            int32_t in = ((int32_t)(i * 997u % 8191u) - 4095) * 256;
            dr_audio_sample(&path[k], e, in, 32768, 1);
        }
        p.frozen = 1;
        dr_configure(e, p);
        settings[k] = p;
    }
    /* Non-constant PCM exposes interpolation errors and phase drift. */
    for (unsigned i = 0; i < 2u * DR_CODEC_RATE; i++) {
        if (i == DR_CODEC_RATE / 2u) {
            settings[1].slice_length = 83;
            dr_configure(&same, settings[1]);
        }
        int32_t tape = dr_audio_sample(&path[0], &engine, 0, 32768, 1);
        int32_t stretch = dr_audio_sample(&path[1], &same, 0, 32768, 1);
        assert(tape == stretch);
    }
}

static void test_slice_modes(void)
{
    dr_init(&engine);
    dr_params p = engine.params;
    p.shared_clock = 1;
    p.loop_mode = DR_LOOP_TAPE;
    p.wet_off = 1;
    p.slice_length = 25;
    dr_configure(&engine, p);
    dr_audio path = {0};
    for (unsigned i = 0; i < DR_CODEC_RATE / 2; i++)
        dr_audio_sample(&path, &engine, i % 100 < 50 ? 1000000 : -1000000, 32768, 1);
    p.frozen = 1;
    dr_configure(&engine, p);
    uint32_t valid = engine.valid, write = engine.write;
    p.loop_mode = DR_LOOP_STRETCH;
    dr_configure(&engine, p);
    uint32_t start = engine.slice_start, cycles = engine.loop_cycles;
    int heard = 0;
    for (unsigned i = 0; i < DR_CODEC_RATE / 2; i++)
        heard |= dr_audio_sample(&path, &engine, 0, 32768, 1) != 0;
    /* The granular engine anchors at the audible position and advances its
     * own heads; reverse order is covered by test_stretch_grains. */
    assert(heard && engine.slice_start == start && engine.loop_cycles > cycles);
    p.loop_mode = DR_LOOP_ENV;
    dr_configure(&engine, p);
    start = engine.slice_start;
    for (unsigned i = 0; i < DR_CODEC_RATE / 2; i++)
        dr_audio_sample(&path, &engine, 6000000, 32768, 1);
    assert(engine.slice_start == start);
    cycles = engine.loop_cycles;
    for (unsigned i = 0; i < DR_CODEC_RATE && engine.slice_start == start; i++)
        dr_audio_sample(&path, &engine, 0, 32768, 1);
    assert(engine.loop_cycles > cycles && engine.slice_start != start);
    assert(engine.write == write && engine.valid == valid && engine.params.frozen);
}

static void test_listening_prints_wet(void)
{
    static int16_t reference[DR_CAPACITY];
    for (unsigned k = 0; k < DR_ROUTES + 2u; k++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.shared_clock = 1;
        p.loop_mode = DR_LOOP_TAPE;
        p.tape_clock = 8;
        p.tape_speed = 5; /* forward, unity */
        p.wet_mode = DR_WET_REVERB;
        p.mix = 16384;
        p.reverb = 24576;
        p.routing = k < DR_ROUTES ? k : DR_ROUTE_LOOP;
        p.wet_off = k == DR_ROUTES;
        p.bypass = k == DR_ROUTES + 1u;
        dr_configure(&engine, p);
        /* MASTER muted: the printed tail must still reach the capture ring. */
        for (unsigned i = 0; i < DR_CODEC_RATE / 2u; i++)
            dr_audio_sample(&path, &engine, i < 1000 ? 8192 * 256 : 0, 0, 1);
        unsigned tail = 0;
        for (unsigned i = 800; i < engine.valid; i++)
            if (engine.memory[i]) tail++;
        if (k == 0) memcpy(reference, engine.memory, engine.valid * sizeof(reference[0]));
        if (k < DR_ROUTES) {
            assert(tail > 100);
            assert(!memcmp(reference, engine.memory, engine.valid * sizeof(reference[0])));
        } else {
            assert(!tail && engine.memory[0] == 8192);
        }
        p.frozen = p.wet_off = 1;
        p.bypass = 0;
        dr_configure(&engine, p);
        int heard_tail = 0;
        for (unsigned i = 0; i < DR_CODEC_RATE / 2u - 4u; i++) {
            int32_t out = dr_audio_sample(&path, &engine, 0, 32768, 1);
            if (i > 3000 && out) heard_tail = 1;
        }
        assert(heard_tail == (k < DR_ROUTES));
    }
}

static void test_reverb_unity_mix(void)
{
    static const int32_t mix[] = {0, 8192, 16384, 32767};
    int32_t echo[4] = {0};
    const int32_t note = 8192 * 256;
    for (unsigned k = 0; k < 4; k++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.shared_clock = 1;
        p.tape_clock = 8;
        p.loop_mode = DR_LOOP_TAPE;
        p.wet_mode = DR_WET_REVERB;
        p.reverb = 0;
        p.mix = mix[k];
        dr_configure(&engine, p);
        for (unsigned i = 0; i < 512; i++)
            assert(dr_audio_sample(&path, &engine, note, 32768, 1) == (k == 3 ? 0 : note));
        for (unsigned i = 0; i < DR_CODEC_RATE / 2u; i++) {
            int32_t out = dr_audio_sample(&path, &engine, 0, 32768, 1);
            if (out > echo[k]) echo[k] = out;
        }
    }
    assert(echo[0] == 0 && echo[1] > 0 && echo[2] == echo[3]);
    assert(echo[2] >= echo[1] * 2 && echo[2] - echo[1] * 2 <= 256);

    for (unsigned route = 0; route < DR_ROUTES; route++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.shared_clock = 1;
        p.tape_clock = 8;
        p.loop_mode = DR_LOOP_TAPE;
        p.wet_mode = DR_WET_REVERB;
        p.mix = 16384;
        p.routing = route;
        p.wet_off = 1; /* Isolate dry loop gain from the printed wet return. */
        dr_configure(&engine, p);
        for (unsigned i = 0; i < DR_CODEC_RATE / 2u; i++)
            dr_audio_sample(&path, &engine, note, 32768, 1);
        /* With Wet off, capture is dry and unattenuated. */
        assert(engine.memory[(engine.write - 1u) & DR_MASK] == note / 256);
        p.frozen = 1;
        /* Reset only the wet history before measuring the loop's first pass. */
        p.wet_mode = DR_WET_DELAY;
        dr_configure(&engine, p);
        p.wet_mode = DR_WET_REVERB;
        p.wet_off = 0;
        dr_configure(&engine, p);
        for (unsigned i = 0; i < 360; i++)
            dr_audio_sample(&path, &engine, 0, 32768, 1);
        /* Clear the reverb once the route ramp has settled. Short reflections
         * can otherwise already be audible by the end of that ramp. */
        p.wet_mode = DR_WET_DELAY;
        dr_configure(&engine, p);
        p.wet_mode = DR_WET_REVERB;
        dr_configure(&engine, p);
        for (unsigned i = 0; i < 8; i++)
            dr_audio_sample(&path, &engine, 0, 32768, 1);
        /* The routed loop is replaced by the wet return: only the Input
         * route keeps a dry copy while the return is still empty. */
        int routed = route != DR_ROUTE_INPUT;
        assert(dr_audio_sample(&path, &engine, 0, 32768, 1) ==
               (routed ? 0 : note));
        assert(dr_audio_sample(&path, &engine, 8388607, 32768, 1) == 8388607);
        if (routed) {
            /* The loop comes back through the reverb taps. */
            int returned = 0;
            for (unsigned i = 0; i < DR_CODEC_RATE / 2u && !returned; i++)
                returned = dr_audio_sample(&path, &engine, 0, 32768, 1) != 0;
            assert(returned);
        }
        /* Wet off plays the dry loop back on every route. */
        p.wet_off = 1;
        dr_configure(&engine, p);
        for (unsigned i = 0; i < 512; i++)
            dr_audio_sample(&path, &engine, 0, 32768, 1);
        assert(dr_audio_sample(&path, &engine, 0, 32768, 1) == note);
    }
    puts("Reverb MIX: unity dry and wet at noon, routed loops replaced, dry return on Wet off PASS");
}

static void test_reverb_morph(void)
{
    unsigned density[3], onset[3], last[3];
    for (unsigned k = 0; k < 3; k++) {
        dr_init(&engine);
        dr_params p = engine.params;
        p.loop_mode = DR_LOOP_TAPE;
        p.wet_mode = DR_WET_REVERB;
        p.mix = 32767;
        p.delay = 16384;
        p.reverb = (int32_t)k * 12288;
        dr_configure(&engine, p);
        density[k] = onset[k] = last[k] = 0;
        for (unsigned i = 0; i < DR_RATE * 3u; i++) {
            int32_t out = dr_process(&engine, i == 0 ? 24000 : 0);
            if (out > 2 || out < -2) {
                if (!onset[k]) onset[k] = i;
                if (i < DR_RATE / 4u) density[k]++;
                last[k] = i;
            }
        }
    }
    assert(onset[0] > DR_RATE / 20u && onset[0] < DR_RATE / 10u);
    assert(onset[2] < DR_RATE / 200u && onset[2] == onset[1]);
    assert(density[0] <= 8 && density[1] > 500 && density[2] > density[1]);
    assert(last[0] > DR_RATE / 4u && last[2] > last[0]);

    /* A musical burst, not just an isolated PCM impulse, excites the tail.
     * TIME must make the wash audibly longer and the longest setting must die. */
    uint64_t late[2] = {0, 0}, ending = 0;
    for (unsigned k = 0; k < 2; k++) {
        dr_init(&engine);
        dr_params p = engine.params;
        p.loop_mode = DR_LOOP_TAPE;
        p.wet_mode = DR_WET_REVERB;
        p.mix = 32767;
        p.delay = k * 24576;
        p.reverb = 24576;
        dr_configure(&engine, p);
        for (unsigned i = 0; i < DR_RATE * 8u; i++) {
            int32_t triangle = (int32_t)(i % 154u);
            if (triangle > 77) triangle = 154 - triangle;
            int32_t out = dr_process(&engine, i < DR_RATE / 4u ? triangle * 512 - 19712 : 0);
            if (i > DR_RATE && i < 2u * DR_RATE) late[k] += (uint64_t)(out * out);
            if (k && i > 7u * DR_RATE) ending += (uint64_t)(out * out);
        }
    }
    assert(late[1] > 500000u && late[1] > late[0] * 16u);
    assert(ending * 1000u < late[1]);
    dr_params p = engine.params;
    for (unsigned i = 0; i < DR_RATE; i++) {
        if (!(i % 1000u)) {
            p.delay = p.reverb = p.delay ? 0 : 24576;
            dr_configure(&engine, p);
        }
        dr_process(&engine, i & 1u ? -32768 : 32767);
    }
    assert(engine.reverb_age == DR_RATE * 9u);
    puts("Reverb: sparse taps, delayed bloom, dense tail, decay and live sweeps PASS");
}

static void test_slice_seams(void)
{
    /* A held constant loop must play without amplitude holes: repeats,
     * contiguous window moves and stretched jumps all stay near the level. */
    dr_init(&engine);
    dr_params p = engine.params;
    p.shared_clock = 1;
    p.loop_mode = DR_LOOP_TAPE;
    p.wet_mode = DR_WET_REVERB;
    p.mix = 16384;
    p.wet_off = 1;
    dr_configure(&engine, p);
    dr_audio path = {0};
    for (uint32_t i = 0; i < DR_CODEC_RATE; i++)
        dr_audio_sample(&path, &engine, 4096 * 256, 32768, 1);
    p.frozen = 1;
    p.slice_length = 25;
    static const struct { uint8_t mode; int8_t modify; } cases[] = {
        {DR_LOOP_STRETCH, 16}, {DR_LOOP_STRETCH, 0}, {DR_LOOP_STRETCH, 1},
        {DR_LOOP_STRETCH, -16}, {DR_LOOP_ENV, 16},
    };
    for (unsigned k = 0; k < sizeof cases / sizeof cases[0]; k++) {
        p.loop_mode = cases[k].mode;
        p.loop_modify = cases[k].modify;
        dr_configure(&engine, p);
        for (uint32_t i = 0; i < 600; i++) /* level, route and wet ramps */
            dr_audio_sample(&path, &engine, 0, 32768, 1);
        int32_t low = 4096, high = 4096;
        for (uint32_t i = 0; i < DR_CODEC_RATE; i++) {
            int32_t out = dr_audio_sample(&path, &engine, 0, 32768, 1) / 256;
            if (out < low) low = out;
            if (out > high) high = out;
        }
        assert(low > 3000 && high < 5200);
    }
    puts("Slice seams: repeats, window moves and overlaps stay level PASS");
}

static void test_reverb_level(void)
{
    /* The wash must keep usable loudness when it replaces the dry signal:
     * measure the return alone (MIX at maximum fades the dry copy out)
     * against a decaying-note phrase, on both knob extremes. */
    static const int32_t knobs[] = {0, 24576};
    for (unsigned t = 0; t < 2; t++) {
        for (unsigned smear = 0; smear < 2; smear++) {
            dr_init(&engine);
            dr_params p = engine.params;
            p.wet_mode = DR_WET_REVERB;
            p.loop_mode = DR_LOOP_TAPE;
            p.mix = 32767;
            p.delay = knobs[t];
            p.reverb = smear ? 24576 : 0;
            dr_configure(&engine, p);
            uint64_t in_acc = 0, out_acc = 0;
            uint32_t peak = 0;
            unsigned clipped = 0;
            for (uint32_t i = 0; i < DR_RATE * 4u; i++) {
                double time = (double)i / DR_RATE;
                double age = fmod(time, 0.2);
                double note = 220.0 * (((int)(time / 0.2) % 3) == 1 ? 1.5 :
                                      ((int)(time / 0.2) % 3) == 2 ? 2.0 : 1.0);
                int32_t input = (int32_t)(16000 * sin(age * note * 6.2831853) *
                                          exp(-age * 18));
                int16_t out = dr_process(&engine, (int16_t)input);
                if (i >= DR_RATE) {
                    in_acc += (uint64_t)((int64_t)input * input);
                    out_acc += (uint64_t)((int64_t)out * out);
                    uint32_t magnitude = (uint32_t)(out < 0 ? -(int32_t)out : out);
                    if (magnitude > peak) peak = magnitude;
                    if (out == 32767 || out == -32768) clipped++;
                }
            }
            /* Multi-tap echoes keep above 0.55 RMS of the phrase, the full
             * wash above 0.45; runaway build-up stays under 2. */
            assert(out_acc * 1000u >= in_acc * (smear ? 203u : 303u));
            assert(out_acc <= in_acc * 4u);
            assert(peak < 30000 && !clipped);
        }
    }
    puts("Reverb level: taps and wash keep the return within a loudness band, bounded PASS");
}

static void test_reverb_decay_curve(void)
{
    /* The lower third should clear quickly without flattening out the
     * long end. Measure after a short, broadband input has stopped. */
    static const int32_t times[] = {7373, 18432, 24576};
    uint64_t first[3] = {0}, second[3] = {0};
    for (unsigned k = 0; k < 3; k++) {
        dr_init(&engine);
        dr_audio path = {0};
        dr_params p = engine.params;
        p.shared_clock = 1;
        p.loop_mode = DR_LOOP_TAPE;
        p.wet_mode = DR_WET_REVERB;
        p.mix = 32767;
        p.delay = times[k];
        p.reverb = 24576;
        dr_configure(&engine, p);
        uint32_t rng = 42;
        for (unsigned i = 0; i < 2u * DR_CODEC_RATE; i++) {
            rng = rng * 1664525u + 1013904223u;
            int32_t input = i < DR_CODEC_RATE / 8u ? ((int32_t)(rng >> 20) - 2048) * 1024 : 0;
            int32_t out = dr_audio_sample(&path, &engine, input, 32768, 1) / 256;
            if (i < DR_CODEC_RATE) first[k] += (uint64_t)(out * out);
            else second[k] += (uint64_t)(out * out);
        }
        assert(first[k] > 1000000u);
    }
    assert(second[0] < first[0] / 1000000u); /* At least 60 dB down. */
    assert(second[1] * 1000u < first[1]);
    assert(second[0] < second[1] && second[1] < second[2]);
    assert(second[2] * 200u > first[2]); /* Max retains an audible tail. */
}

static void test_reverb_shift(void)
{
    /* At 16 kHz, check the wanted sideband, its image and the original tone.
     * Use a one-second window after the allpass startup has settled. */
    static const unsigned hz[] = {403, 397, 400};
    dr_reverb_shift shift = {0};
    double re[3] = {0}, im[3] = {0};
    for (unsigned i = 0; i < 32000u; i++) {
        double t = i * 6.283185307179586 / 16000;
        int32_t out = dr_shift_up(&shift, (int32_t)(12000 * cos(400 * t)), 805306u);
        if (i < 16000u) continue;
        for (unsigned k = 0; k < 3u; k++) {
            re[k] += out * cos(hz[k] * t);
            im[k] += out * sin(hz[k] * t);
        }
    }
    assert(hypot(re[0], im[0]) / 8000 > 11000);
    for (unsigned k = 1; k < 3u; k++)
        assert(hypot(re[k], im[k]) < hypot(re[0], im[0]) / 30);
    for (unsigned i = 0; i < 32000u; i++)
        dr_shift_up(&shift, 0, 805306u);
    assert(dr_shift_up(&shift, 0, 805306u) == 0);

    dr_init(&engine);
    dr_params p = engine.params;
    p.wet_mode = DR_WET_REVERB;
    p.reverb = 18432;
    dr_configure(&engine, p);
    for (unsigned i = 0; i < DR_RATE / 2u; i++)
        dr_process(&engine, i & 16u ? 12000 : -12000);
    assert(engine.reverb_shift.phase == 0);
    p.reverb = 24576;
    dr_configure(&engine, p);
    for (unsigned i = 0; i < DR_RATE / 2u; i++)
        dr_process(&engine, i & 16u ? 12000 : -12000);
    assert(engine.reverb_shift.phase != 0);
    p.wet_mode = DR_WET_DELAY;
    dr_configure(&engine, p);
    assert(engine.reverb_shift.phase == 0);
}

int main(void)
{
    test_usb_input_to_loop();
    test_reverb_decay_curve();
    test_reverb_shift();
    test_reverb_morph();
    test_reverb_level();
    test_listening_prints_wet();
    test_reverb_unity_mix();
    test_slice_modes();
    test_slice_seams();
    test_stretch_grains();
    test_stretch_stereo();
    test_stretch_overdub();
    test_stretch_progression();
    test_stretch_unity();
    test_tape_overdub();
    assert(dr_rj24(0x00800000u) == -8388608);
    assert(dr_rj24(0xff7fffffu) == 8388607);
    assert(dr_rj24(0xffffffffu) == -1);
    assert(dr_sat(-99999) == -32768 && dr_sat(99999) == 32767);
    assert(dr_gain24(-8388608, 16384) == -4194304);
    assert(dr_gain24(8388607, 16384) == 4194303);
    assert(dr_gain24(257, 16384) == 128); /* do not quantize bypass to PCM16 */
    assert(dr_gain24(-257, 0) == 0);
    assert(dr_gain24(8388607, 99999) == 8388607);
    assert(dr_master_gain(0) == 0);
    assert(dr_master_gain(512) > 16384 && dr_master_gain(512) < 16410);
    assert(dr_master_gain(1023) == 32768);
    assert(dr_gain24(-8388608, dr_master_gain(1023)) == -8388608);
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
    test_slip();
    test_wet_freeze();
    test_tape();
    test_shared_clock();
    test_shared_grains();
    test_capture_switch();
    test_wet_switch_and_cycles();
    test_tape_routing();
    puts("Wet switch: independent Tape playback, dry return, capture/playback cycle counters PASS");
    puts("Capture switch: bounded Tape edges, rapid reversals, dry continuity PASS");
    puts("Shared CLOCK: live grains, frozen retime, clean refill, in-flight echo, Slip history PASS");
    puts("Tape: 11 capture rates, frozen pitch and period, reverse, refill, bypass PASS");
    puts("Slip: forward/reverse, semitone rate, ring wrap, overlap, mode isolation PASS");
    puts("Delay: impulse timing, feedback, fixed-tap transitions, capture, bypass PASS");
    puts("Realtime DSP: RJ24, saturation, bypass, wrap, freeze, reverse, bounded voices, determinism PASS");
    printf("Realtime engine storage: %zu bytes\n", sizeof(engine));
    return 0;
}
