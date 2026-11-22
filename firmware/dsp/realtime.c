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
#define DR_SLIP_FADE 48u
const uint16_t dr_tape_rates[DR_TAPE_CLOCKS] = {
    1000, 1500, 2000, 3000, 4000, 6000, 8000, 12000, 16000, 24000, 32000,
};
static const int8_t dr_tape_speeds[DR_TAPE_SPEEDS] = {-8, -4, -2, -1, 1, 2, 4, 8};

static void dr_tape_configure(dr_engine *e, const dr_params *p)
{
    const dr_params *old = &e->params;
    if (old->loop_mode != p->loop_mode) {
        /* The two loop engines interpret PCM at different rates. Switch while
         * listening and start a fresh history, without clearing PCM in the ISR. */
        e->valid = e->write = e->tape_fresh = e->tape_tick = e->tape_span = 0;
        e->tape_sum = 0;
        for (uint32_t i = 0; i < DR_GRAINS; i++) e->grains[i].duration = 0;
    }
    if (p->loop_mode != DR_LOOP_TAPE) return;
    if (!p->frozen && old->tape_clock != p->tape_clock) {
        e->tape_fresh = e->tape_tick = 0;
        e->tape_sum = 0;
    }
    if (p->frozen && e->valid) {
        uint32_t length = (e->valid * p->tape_length + 99u) / 100u;
        uint32_t span = length * DR_CODEC_RATE;
        if (!old->frozen) {
            e->tape_capture_clock = p->tape_clock;
            e->tape_mixed = old->tape_clock != p->tape_clock || e->tape_fresh < e->valid;
            e->tape_phase = p->tape_speed < 4u ? span - DR_CODEC_RATE : 0u;
            e->tape_tick = 0;
            e->tape_sum = 0;
        } else if (e->tape_phase >= span) {
            e->tape_phase %= span;
        }
        e->tape_span = span;
    } else {
        e->tape_span = 0;
        if (old->frozen && e->tape_capture_clock != p->tape_clock) {
            e->tape_fresh = e->tape_tick = 0;
            e->tape_sum = 0;
        }
    }
    e->tape_step = (int32_t)dr_tape_rates[p->tape_clock] * dr_tape_speeds[p->tape_speed] / 2;
}
/* At the longest size and slowest Clock, a 1x reverse head ages by two windows. */
_Static_assert(2u * DR_SLIP_MAX_MS * DR_RATE / 500u < DR_CAPACITY, "Slip history must hold a full reverse read");
_Static_assert(DR_SLIP_MIN_MS * DR_RATE / 2000u / 2u > 2u * DR_SLIP_FADE, "Slip needs room for both fades");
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
    if (p.loop_mode >= DR_LOOP_MODES) p.loop_mode = DR_LOOP_GRAINS;
    if (engine->params.frozen || p.frozen) p.loop_mode = engine->params.loop_mode;
    p.tape_clock = (uint8_t)dr_limit(p.tape_clock, 0, DR_TAPE_CLOCKS - 1);
    p.tape_length = (uint8_t)dr_limit(p.tape_length, 1, 100);
    p.tape_speed = (uint8_t)dr_limit(p.tape_speed, 0, DR_TAPE_SPEEDS - 1);
    dr_tape_configure(engine, &p);
    if (p.wet_mode >= DR_WET_MODES) p.wet_mode = DR_WET_BASELINE;
    p.delay_ms = dr_limit(p.delay_ms, DR_DELAY_MIN_MS, DR_DELAY_MAX_MS);
    p.feedback = dr_limit(p.feedback, 0, 32768);
    p.slip_ms = dr_limit(p.slip_ms, DR_SLIP_MIN_MS, DR_SLIP_MAX_MS);
    p.slip_pitch = dr_limit(p.slip_pitch, DR_SLIP_MIN_PITCH, DR_SLIP_MAX_PITCH);
    if (p.wet_mode == DR_WET_SLIP && engine->params.wet_mode != p.wet_mode) {
        engine->slip_write = engine->slip_filled = engine->slip_next = 0;
        engine->slip_voices[0].duration = engine->slip_voices[1].duration = 0;
    }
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
        .slip_ms = 80, .slip_pitch = 7,
        .tape_clock = DR_TAPE_CLOCK_DEFAULT, .tape_length = 100, .tape_speed = 5,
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
        engine->wet_history[(engine->wet_delay_write - length) & 16383u] : 0;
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
    engine->wet_history[engine->wet_delay_write] =
        dr_sat(input + echo * engine->params.feedback / 32768);
    engine->wet_delay_write = (engine->wet_delay_write + 1u) & 16383u;
    if (engine->delay_filled < 16384u) engine->delay_filled++;
    return echo;
}

static int32_t dr_slip(dr_engine *engine, int16_t input)
{
    static const int32_t semitone_q16[] = {
        65536, 69433, 73562, 77936, 82570, 87480, 92682,
        98193, 104032, 110218, 116772, 123715, 131072,
    };
    uint32_t write = engine->slip_write;
    engine->wet_history[write] = input;
    engine->slip_write = (write + 1u) & DR_MASK;
    if (engine->slip_filled < DR_CAPACITY) engine->slip_filled++;

    if (engine->slip_next) {
        engine->slip_next--;
    } else {
        uint32_t length = (uint32_t)engine->params.slip_ms * DR_RATE /
                          (uint32_t)engine->params.clock_milli;
        if (engine->slip_filled >= length) {
            int32_t pitch = engine->params.slip_pitch;
            uint32_t rate = (uint32_t)semitone_q16[pitch < 0 ? -pitch - 1 : pitch];
            dr_grain *a = &engine->slip_voices[0];
            dr_grain *v = a->age >= a->duration ? a : &engine->slip_voices[1];
            v->phase = ((pitch < 0 ? write : (write - (length - 1u)) & DR_MASK) << 16);
            v->duration = ((length - 1u) << 16) / rate + 1u;
            v->step = pitch < 0 ? -(int32_t)rate : (int32_t)rate;
            v->age = 0;
            engine->slip_next = v->duration - DR_SLIP_FADE - 1u;
        }
    }

    int32_t sum = 0;
    for (uint32_t i = 0; i < 2u; i++) {
        dr_grain *v = &engine->slip_voices[i];
        if (v->age >= v->duration) continue;
        uint32_t index = v->phase >> 16;
        int32_t a = engine->wet_history[index];
        int32_t b = engine->wet_history[(index + 1u) & DR_MASK];
        int32_t sample = a + (b - a) * (int32_t)((v->phase & 65535u) >> 1) / 32768;
        uint32_t remaining = v->duration - v->age;
        uint32_t weight = v->age < DR_SLIP_FADE ? v->age :
                          remaining < DR_SLIP_FADE ? remaining : DR_SLIP_FADE;
        sum += sample * (int32_t)weight;
        v->phase = (v->phase + (uint32_t)v->step) & DR_PHASE_MASK;
        v->age++;
    }
    return sum / (int32_t)DR_SLIP_FADE;
}

int16_t dr_process(dr_engine *engine, int16_t input)
{
    uint32_t mode = engine->params.wet_mode;
    int separate_wet = mode != DR_WET_BASELINE;
    int32_t live_wet = mode == DR_WET_SLIP ? dr_slip(engine, input) :
                       mode == DR_WET_DELAY ? dr_delay_echo(engine, input) : 0;
    int32_t dry = (int32_t)input * (32767 - engine->params.mix);
    int tape = engine->params.loop_mode == DR_LOOP_TAPE;
    if (!tape && !engine->params.frozen) {
        int16_t captured = separate_wet && !engine->params.bypass ?
            dr_sat((dry + live_wet * engine->params.mix) / 32768) : input;
        uint32_t bin = engine->write >> 8;
        uint32_t magnitude = (uint32_t)(captured < 0 ? -(int32_t)captured : captured);
        if (!(engine->write & 255u)) engine->peaks[bin] = 0;
        if (magnitude > engine->peaks[bin]) engine->peaks[bin] = (uint16_t)magnitude;
        engine->memory[engine->write] = captured;
        engine->write = (engine->write + 1u) & DR_MASK;
        if (engine->valid < DR_CAPACITY) engine->valid++;
    }
    if (!tape && engine->valid) {
        engine->birth_phase += (uint32_t)(engine->params.density * engine->params.clock_milli);
        if (engine->birth_phase >= DR_RATE * 1000u) {
            engine->birth_phase -= DR_RATE * 1000u;
            dr_birth(engine);
        }
    } else if (!tape && !separate_wet) {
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
    if (separate_wet && !engine->params.frozen) wet = 0;
    /* Average is bounded by a full-scale grain sample. Sum in sample units
     * for the separate wet path so neither Q15 product sum can overflow. */
    int32_t mixed = (dry + wet / 8 * engine->params.mix) / 32768;
    int16_t effected = separate_wet ? dr_sat(mixed + live_wet * engine->params.mix / 32768) :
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

static int32_t dr_tape_sample(dr_engine *e, int16_t input)
{
    if (!e->params.frozen) {
        /* Integrate PCM over the exact interval between recording ticks.
         * At most one write per codec frame. Box filtering is intentionally
         * simple and is not a steep anti-alias filter at the lowest rates. */
        uint32_t rate = dr_tape_rates[e->params.tape_clock];
        uint32_t tick = e->tape_tick + rate;
        if (tick < DR_CODEC_RATE) {
            e->tape_tick = tick;
            e->tape_sum += input * (int32_t)rate;
        } else {
            uint32_t carry = tick - DR_CODEC_RATE;
            int16_t sample = (int16_t)((e->tape_sum + input * (int32_t)(rate - carry)) /
                                       (int32_t)DR_CODEC_RATE);
            uint32_t bin = e->write >> 8;
            uint32_t peak = (uint32_t)(sample < 0 ? -(int32_t)sample : sample);
            if (!(e->write & 255u)) e->peaks[bin] = 0;
            if (peak > e->peaks[bin]) e->peaks[bin] = (uint16_t)peak;
            e->memory[e->write] = sample;
            e->write = (e->write + 1u) & DR_MASK;
            if (e->valid < DR_CAPACITY) e->valid++;
            if (e->tape_fresh < DR_CAPACITY) e->tape_fresh++;
            e->tape_tick = carry;
            e->tape_sum = input * (int32_t)carry;
        }
        return 0;
    }
    if (!e->tape_span) return 0;
    uint32_t oldest = (e->write - e->valid) & DR_MASK;
    uint32_t index = e->tape_phase / DR_CODEC_RATE;
    uint32_t frac = e->tape_phase - index * DR_CODEC_RATE;
    uint32_t next = e->tape_phase - frac + DR_CODEC_RATE == e->tape_span ? 0 : index + 1u;
    int32_t a = e->memory[(oldest + index) & DR_MASK];
    int32_t b = e->memory[(oldest + next) & DR_MASK];
    int32_t phase = (int32_t)e->tape_phase + e->tape_step;
    if (phase < 0 || phase >= (int32_t)e->tape_span) {
        phase %= (int32_t)e->tape_span;
        if (phase < 0) phase += (int32_t)e->tape_span;
    }
    e->tape_phase = (uint32_t)phase;
    return a + (b - a) * (int32_t)(frac >> 1) / (int32_t)DR_RATE;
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
        if (engine->params.loop_mode == DR_LOOP_TAPE) {
            int32_t tape = dr_tape_sample(engine, (int16_t)(input / 256));
            wet = dr_sat(wet + tape * engine->params.mix / 32768);
        }
        if (!engine->params.bypass) output = wet * 256;
        audio->phase ^= 1u;
    }
    return dr_gain24(output, gain);
}
