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

#define DR_TAPE_RAMP 256u /* ~5.8 ms at codec rate */
#define DR_GRAIN_RAMP (DR_TAPE_RAMP / 2u) /* legacy half-rate wet engine */
#define DR_WET_RAMP 128u
#define DR_TAP_FADE (DR_RATE * 20u / 1000u)
#define DR_SLIP_FADE 48u
const uint16_t dr_tape_rates[DR_TAPE_CLOCKS] = {
    1000, 1500, 2000, 3000, 4000, 6000, 8000, 12000, 16000, 24000, 32000,
};
static const int8_t dr_tape_speeds[DR_TAPE_SPEEDS] = {-8, -4, -2, -1, 1, 2, 4, 8};

static uint32_t dr_reference_rate(const dr_params *p)
{
    return p->shared_clock ? DR_SHARED_REF : DR_RATE;
}

static int32_t dr_effect_scale(const dr_params *p)
{
    return p->shared_clock ? 1000 : p->clock_milli;
}

static void dr_reset_capture(dr_engine *e, uint32_t birth_limit)
{
    e->valid = e->write = e->tape_fresh = e->tape_tick = e->tape_span = 0;
    e->tape_sum = 0;
    e->birth_phase = birth_limit;
    for (uint32_t i = 0; i < DR_GRAINS; i++) e->grains[i].duration = 0;
}

static void dr_tape_configure(dr_engine *e, const dr_params *p)
{
    const dr_params *old = &e->params;
    uint32_t rate = dr_tape_rates[p->tape_clock];
    if (old->shared_clock != p->shared_clock ||
        (old->loop_mode != p->loop_mode && !p->shared_clock)) {
        /* Do not reinterpret a legacy history as shared-clock PCM. */
        dr_reset_capture(e, p->shared_clock ? rate * 1000u : e->birth_phase);
    }
    if (p->loop_mode != DR_LOOP_TAPE && !p->shared_clock) return;
    if (!p->frozen && p->shared_clock &&
        (old->tape_clock != p->tape_clock ||
         (old->frozen && e->tape_capture_clock != p->tape_clock))) {
        dr_reset_capture(e, rate * 1000u);
        e->reset_clock_input = 1;
    } else if (!p->frozen && !p->shared_clock && old->tape_clock != p->tape_clock) {
        e->tape_fresh = e->tape_tick = 0;
        e->tape_sum = 0;
    }
    if (p->shared_clock && p->frozen && old->tape_clock != p->tape_clock)
        e->birth_phase = e->birth_phase / dr_tape_rates[old->tape_clock] * rate;
    if (p->frozen && e->valid) {
        uint32_t length = (e->valid * p->tape_length + 99u) / 100u;
        uint32_t span = length * DR_CODEC_RATE;
        if (!old->frozen) {
            e->tape_capture_clock = p->shared_clock ? old->tape_clock : p->tape_clock;
            e->tape_mixed = !p->shared_clock &&
                (old->tape_clock != p->tape_clock || e->tape_fresh < e->valid);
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
    e->tape_step = (int32_t)rate * dr_tape_speeds[p->tape_speed] / 2;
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
    p.wet_off = p.wet_off != 0;
    if (p.routing >= DR_ROUTES) p.routing = DR_ROUTE_INPUT;
    engine->tape_rising = p.frozen;
    /* Keep PCM frozen until the last release-ramp sample has played. */
    if (engine->params.loop_mode != DR_LOOP_GRAINS && engine->tape_level)
        p.frozen = 1;
    if (p.loop_mode >= DR_LOOP_MODES) p.loop_mode = DR_LOOP_GRAINS;
    p.shared_clock = p.shared_clock != 0;
    if (engine->params.frozen || p.frozen) {
        p.shared_clock = engine->params.shared_clock;
        if (!p.shared_clock || p.loop_mode == DR_LOOP_GRAINS || engine->params.loop_mode == DR_LOOP_GRAINS)
            p.loop_mode = engine->params.loop_mode;
    }
    p.tape_clock = (uint8_t)dr_limit(p.tape_clock, 0, DR_TAPE_CLOCKS - 1);
    p.tape_length = (uint8_t)dr_limit(p.tape_length, 1, 100);
    p.tape_speed = (uint8_t)dr_limit(p.tape_speed, 0, DR_TAPE_SPEEDS - 1);
    p.slice_length = (uint8_t)dr_limit(p.slice_length, 1, 100);
    p.loop_modify = (int8_t)dr_limit(p.loop_modify, -16, 16);
    if ((!engine->params.frozen && p.frozen) || engine->params.loop_mode != p.loop_mode) {
        engine->slice_start = engine->tape_phase / DR_CODEC_RATE;
        engine->slice_phase = engine->env_envelope = 0;
        engine->slice_plan = 0;
        engine->soft_hop = 0;
        engine->stretch_mid_level = 0;
        engine->stretch_mid_overlap = 0;
        engine->stretch_mid_started = 0;
    }
    dr_tape_configure(engine, &p);
    p.overdub = p.overdub && engine->tape_rising && dr_can_overdub(&p) && engine->tape_span;
    if (!p.overdub) engine->dub_level = 0;
    if (p.frozen && engine->params.loop_mode != p.loop_mode && p.loop_mode == DR_LOOP_TAPE && engine->tape_span)
        engine->tape_phase = (engine->slice_start * DR_CODEC_RATE) % engine->tape_span;
    int clock_path_changed = p.shared_clock != engine->params.shared_clock;
    if (clock_path_changed) {
        engine->space_age = 0;
        engine->birth_phase = (p.shared_clock ? dr_tape_rates[p.tape_clock] : DR_RATE) * 1000u;
        engine->grain_level = 0;
        for (uint32_t i = 0; i < 4; i++) engine->comb_damp[i] = 0;
    }
    if (p.wet_mode >= DR_WET_MODES) p.wet_mode = DR_WET_BASELINE;
    int wet_changed = clock_path_changed || engine->params.wet_mode != p.wet_mode;
    p.wet_frozen = p.wet_frozen && !p.wet_off && !p.bypass && p.wet_mode != DR_WET_BASELINE;
    if ((p.wet_mode == DR_WET_REVERB || engine->params.wet_mode == DR_WET_REVERB) &&
        (clock_path_changed || engine->params.wet_mode != p.wet_mode)) {
        engine->space_age = 0;
        engine->reverb_age = 0;
        engine->reverb_time = (uint32_t)p.delay * 256u;
        engine->reverb_smear = (uint32_t)p.reverb * 256u;
        engine->reverb_low = 0;
        engine->reverb_shift = (dr_reverb_shift){0};
        for (uint32_t i = 0; i < 8; i++) engine->reverb_damp[i] = 0;
        for (uint32_t i = 0; i < 4; i++) engine->comb_damp[i] = 0;
    }
    p.delay_ms = dr_limit(p.delay_ms, DR_DELAY_MIN_MS, DR_DELAY_MAX_MS);
    p.feedback = dr_limit(p.feedback, 0, 32768);
    p.slip_ms = dr_limit(p.slip_ms, DR_SLIP_MIN_MS, DR_SLIP_MAX_MS);
    p.slip_pitch = dr_limit(p.slip_pitch, DR_SLIP_MIN_PITCH, DR_SLIP_MAX_PITCH);
    if (p.wet_mode == DR_WET_SLIP && (clock_path_changed || engine->params.wet_mode != p.wet_mode)) {
        engine->slip_write = engine->slip_filled = engine->slip_next = 0;
        engine->slip_start = engine->slip_length = 0;
        engine->slip_voices[0].duration = engine->slip_voices[1].duration = 0;
    }
    if (p.wet_mode == DR_WET_DELAY) {
        engine->delay_target = (uint32_t)p.delay_ms * dr_reference_rate(&p) / (uint32_t)dr_effect_scale(&p);
        if (clock_path_changed || engine->params.wet_mode != p.wet_mode) {
            engine->delay_length = engine->delay_target;
            engine->delay_fade = engine->delay_filled = engine->wet_delay_write = 0;
        }
    }
    if (wet_changed) {
        engine->reverb_hold_length = engine->reverb_hold_age = 0;
        engine->wet_was_frozen = engine->wet_fade = 0;
    }
    int32_t old_clock = engine->params.clock_milli;
    if (!p.shared_clock && old_clock > 0 && p.clock_milli != old_clock) {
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
    engine->wet_level = DR_WET_RAMP;
    engine->source_phase = (DR_CAPACITY / 2u) << 16;
    engine->birth_phase = DR_RATE * 1000u;
    dr_configure(engine, (dr_params){
        .size_ms = 160, .density = 35, .spray_ms = 50,
        .rate_q16 = 65536, .scan_milli = 80,
        .mix = 20000, .delay = 8000, .reverb = 9000, .clock_milli = 1000,
        .delay_ms = 180, .feedback = 18000,
        .slip_ms = 80, .slip_pitch = 7,
        .tape_clock = DR_TAPE_CLOCK_DEFAULT, .tape_length = 100, .tape_speed = 5, .slice_length = 12,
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
    int32_t scale = dr_effect_scale(&engine->params);
    int32_t reference = engine->params.shared_clock ?
        dr_tape_rates[engine->params.tape_clock] : (int32_t)DR_RATE;
    for (uint32_t i = 0; i < DR_GRAINS; i++) {
        dr_grain *g = &engine->grains[i];
        if (g->age < g->duration) continue;
        engine->rng ^= engine->rng << 13;
        engine->rng ^= engine->rng >> 17;
        engine->rng ^= engine->rng << 5;
        int32_t random = (int32_t)(engine->rng & 65535u) - 32768;
        int32_t spread = engine->params.spray_ms * reference / 1000;
        int32_t start = (int32_t)((engine->source_phase >> 16) % engine->valid) +
                        random * spread / 32768;
        start %= (int32_t)engine->valid;
        if (start < 0) start += (int32_t)engine->valid;
        *g = (dr_grain){
            .phase = (uint32_t)start << 16,
            .duration = (uint32_t)(engine->params.size_ms * reference / scale),
            .step = engine->params.rate_q16 / 1000 * scale +
                    engine->params.rate_q16 % 1000 * scale / 1000,
            .id = ++engine->serial,
        };
        return;
    }
    engine->rejected++;
}

static int32_t dr_space(dr_engine *engine, int32_t input)
{
    static const uint32_t lengths[4] = {1499, 1601, 1867, 1999};
    uint32_t scale = (uint32_t)dr_effect_scale(&engine->params);
    uint32_t length = 180u * dr_reference_rate(&engine->params) / scale;
    uint32_t read = (engine->delay_write - length) & 16383u;
    int32_t echo = engine->space_age >= length ? engine->delay_line[read] : 0;
    engine->delay_line[engine->delay_write] = dr_sat(input + echo * 18000 / 32768);
    engine->delay_write = (engine->delay_write + 1u) & 16383u;
    int32_t feed = input + echo * engine->params.delay / 32768;
    int32_t tail = 0;
    for (uint32_t k = 0; k < 4u; k++) {
        length = lengths[k] * 1000u / scale;
        uint32_t pos = engine->comb_write[k];
        int32_t delayed = engine->space_age >= length ? engine->comb[k][(pos - length) & 4095u] : 0;
        engine->comb_damp[k] += (delayed - engine->comb_damp[k]) / 4;
        engine->comb[k][pos] = dr_sat(feed / 4 + engine->comb_damp[k] * 25000 / 32768);
        engine->comb_write[k] = (pos + 1u) & 4095u;
        tail += delayed;
    }
    if (engine->space_age < 16384u) engine->space_age++;
    return feed + (tail / 4) * engine->params.reverb / 32768;
}

static int32_t dr_reverb_read(const int16_t *ring, uint32_t mask, uint32_t age, uint32_t delay)
{
    uint32_t whole = delay >> 8;
    if (age < whole) return 0;
    int32_t a = ring[(age - whole) & mask];
    int32_t b = age > whole ? ring[(age - whole - 1u) & mask] : 0;
    return a + (b - a) * (int32_t)(delay & 255u) / 256;
}

enum { DR_REVERB_HISTORY = 8192, DR_FREEZE_FADE = 64 };

static uint32_t dr_reverb_size(uint32_t time)
{
    uint32_t size = 49152u + time / 96u; /* 0.75–1.75, Q16 */
    if (time > 18432u * 256u)
        size += (time - 18432u * 256u) / 128u; /* Extra space in the last quarter. */
    return size;
}

static int32_t dr_reverb_freeze(dr_engine *e)
{
    if (!e->reverb_hold_length) return 0;
    uint32_t age = e->reverb_hold_age++;
    uint32_t at = (e->reverb_hold_start + e->reverb_hold_at) & (DR_REVERB_HISTORY - 1u);
    int32_t x = e->wet_history[at];

    /* Recirculate through three allpasses. Their lattice rotations are unity
     * gain in the ideal case; the stages actually rewrite the held waveform.
     * At zero smear the rotations are identities on the audio, not a dry
     * crossfade to a backup of the original. Use the spare Wet ring space. */
    static const uint16_t lengths[] = {73, 149, 307};
    e->reverb_hold_smear += (e->params.reverb * 256 - e->reverb_hold_smear) / 256;
    int32_t t = e->reverb_hold_smear / 768; /* Q15 tan(theta/2), at most 0.25. */
    int32_t s = t ? t * 65536 / (32768 + t * t / 32768) : 0; /* Q15 sin(theta) */
    for (uint32_t k = 0; k < 3; k++) {
        uint32_t slot = DR_REVERB_HISTORY + k * 512u + (age & 511u);
        if (!t) {
            e->wet_history[slot] = 0;
            continue;
        }
        int32_t d = age < lengths[k] ? 0 :
            e->wet_history[DR_REVERB_HISTORY + k * 512u + ((age - lengths[k]) & 511u)];
        /* A rotation via three lifting steps; round symmetrically so quiet
         * sustained audio does not systematically lose a bit on every pass. */
        int32_t a = t * d;
        x += (a + (a < 0 ? -16384 : 16384)) / 32768;
        int32_t b = s * x;
        d = (b + (b < 0 ? -16384 : 16384)) / 32768 - d;
        a = t * d;
        x -= (a + (a < 0 ? -16384 : 16384)) / 32768;
        e->wet_history[slot] = dr_sat(d);
    }
    e->wet_history[at] = dr_sat(x);
    if (age && !e->reverb_hold_at)
        e->reverb_hold_seam = e->wet_last - x;
    if (e->reverb_hold_at < DR_FREEZE_FADE)
        x += e->reverb_hold_seam * (int32_t)(DR_FREEZE_FADE - e->reverb_hold_at) / DR_FREEZE_FADE;
    if (++e->reverb_hold_at == e->reverb_hold_length) e->reverb_hold_at = 0;
    return x;
}

static int32_t dr_wet_reverb(dr_engine *e, int16_t input)
{
    static const uint16_t taps[] = {937, 1783, 2861, 4187};
    static const uint8_t tap_rates[] = {2, 5, 3, 7};
    static const uint16_t diffusion[] = {53, 127, 241, 397};
    static const uint16_t tank[] = {397, 491, 569, 661, 773, 853, 937, 1009};
    /* Q14, one row per eighth of TIME. For each nominal scaled tank
     * length L, gain = 10^(-3 * L / (16000 * RT60)).
     * RT60 targets (seconds): .42, .53, .68, .88, 1.2, 1.75, 2.5, 4.3, 10.5.
     * Damping and modulation further shape the actual decay. CLOCK still
     * scales the whole response because the gains live in the tick domain. */
    static const uint16_t decay[][8] = {
        {12064, 11221, 10566, 9842, 9028, 8488, 7956, 7526},
        {12346, 11546, 10922, 10228, 9444, 8920, 8402, 7981},
        {12734, 11996, 11416, 10769, 10029, 9533, 9038, 8634},
        {13160, 12495, 11968, 11376, 10694, 10232, 9768, 9388},
        {13705, 13138, 12685, 12171, 11573, 11164, 10750, 10408},
        {14320, 13870, 13508, 13093, 12605, 12267, 11923, 11635},
        {14783, 14427, 14139, 13806, 13411, 13136, 12853, 12616},
        {15299, 15053, 14852, 14618, 14338, 14141, 13938, 13766},
        {15874, 15756, 15658, 15544, 15405, 15308, 15206, 15119},
    };
    static const uint16_t pickup[] = {109, 179, 233, 311, 151, 283, 379, 463};
    static const uint8_t steps[] = {2, 5, 3, 7, 4, 8, 5, 11};
    if (e->params.wet_frozen) {
        if (!e->wet_was_frozen) {
            /* One repeat window based on the longest tap. Include the actual
             * wet return, even when the source has gone silent but the tank
             * still has a tail. Do not copy or clear PCM in the audio thread. */
            uint32_t length = (taps[3] * dr_reverb_size(e->reverb_time)) >> 16;
            e->reverb_hold_length = length < e->reverb_age ? length : e->reverb_age;
            e->reverb_hold_start = (e->reverb_age - e->reverb_hold_length) & (DR_REVERB_HISTORY - 1u);
            e->reverb_hold_at = e->reverb_hold_age = 0;
            e->reverb_hold_smear = e->reverb_hold_seam = 0;
            if (e->reverb_hold_length < DR_FREEZE_FADE) e->reverb_hold_length = 0;
        }
        return dr_reverb_freeze(e);
    }
    uint32_t age = e->reverb_age++;
    /* Slew moving taps and the wet morph without resetting the tail. */
    e->reverb_time += ((int32_t)((uint32_t)e->params.delay * 256u) - (int32_t)e->reverb_time) / 256;
    e->reverb_smear += ((int32_t)((uint32_t)e->params.reverb * 256u) - (int32_t)e->reverb_smear) / 128;
    int32_t smear = (int32_t)((e->reverb_smear + 128u) >> 8);
    uint32_t size = dr_reverb_size(e->reverb_time);
    uint32_t decay_position = e->reverb_time >> 8;
    uint32_t row = decay_position / 3072u;
    if (row > 7u) row = 7u;
    int32_t fraction = (int32_t)(decay_position - row * 3072u);
    /* The repeat cluster: four weighted taps, each warped by its own slow LFO
     * as the smearing opens. The repeats blur but stay audible under the wash. */
    int32_t early = 0;
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t phase = (age * tap_rates[k] + k * 19013u) & 65535u;
        int32_t triangle = (int32_t)(phase < 32768u ? phase : 65536u - phase) - 16384;
        int32_t warp = triangle * smear / 262144;
        warp = warp * (int32_t)(taps[k] * size >> 16) / 2048; /* Q8, under 0.3% */
        early += dr_reverb_read(e->delay_line, 8191u, age,
                                (uint32_t)((int32_t)(taps[k] * size >> 8) + warp)) * (4 - (int32_t)k);
    }
    early /= 8;
    /* Two short reflections start the wash before the first repeat and give
     * the low-TIME end its comb-filter flavor. */
    int32_t near = dr_reverb_read(e->delay_line, 8191u, age, 29u * size >> 8) * 3 / 8;
    near += dr_reverb_read(e->delay_line, 8191u, age, 149u * size >> 8) / 4;

    /* Diffuse the same repeat cluster, with an earlier feed for the bloom. */
    int32_t diffuse = dr_reverb_read(e->delay_line, 8191u, age, 179u * size >> 8);
    diffuse = diffuse * 3 / 4 + early / 2;
    e->delay_line[age & 8191u] = input;
    e->reverb_low += (diffuse * 256 - e->reverb_low) / 48;
    diffuse -= e->reverb_low / 256;
    int32_t inject[2];
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t length = diffusion[k];
        int16_t *line = e->delay_line + 8192u + k * 512u;
        int32_t delayed = age >= length ? line[(age - length) & 511u] : 0;
        int32_t out = delayed - diffuse * 5 / 8;
        line[age & 511u] = dr_sat(diffuse + out * 5 / 8);
        diffuse = out;
        if (k >= 2) inject[k - 2u] = out / 4;
    }
    int32_t mixed[8], tail = 0;
    /* Split the four inactive comb buffers into eight independently moving lines. */
    for (uint32_t k = 0; k < 8; k++) {
        const int16_t *line = e->comb[k / 2u] + (k & 1u) * 2048u;
        uint32_t phase = (age * steps[k] + k * 19013u) & 65535u;
        int32_t triangle = (int32_t)(phase < 32768u ? phase : 65536u - phase) - 16384;
        int32_t offset = triangle / (k & 1u ? 30 : 45);
        uint32_t length = (uint32_t)((int32_t)(tank[k] * size >> 8) + offset);
        int32_t d = dr_reverb_read(line, 2047u, age, length);
        /* Blend a lowpass with the unfiltered read. Unity at DC keeps the
         * TIME feedback mapping intact; highs are not fully filtered out. */
        e->reverb_damp[k] += (d * 256 - e->reverb_damp[k]) / 4;
        mixed[k] = (e->reverb_damp[k] + d * 256) / 512;
        int32_t bloom = dr_reverb_read(line, 2047u, age, pickup[k] * size >> 8);
        tail += k & 1u ? -(bloom + d) : bloom + d;
    }
    /* Normalized Hadamard: preserve energy in the mixer; decay in the feedback. */
    for (uint32_t stride = 1; stride < 8; stride *= 2)
        for (uint32_t i = 0; i < 8; i += 2 * stride)
            for (uint32_t j = i; j < i + stride; j++) {
                int32_t a = mixed[j], b = mixed[j + stride];
                mixed[j] = a + b;
                mixed[j + stride] = a - b;
            }
    for (uint32_t k = 0; k < 8; k++) {
        int16_t *line = e->comb[k / 2u] + (k & 1u) * 2048u;
        int32_t normalized = mixed[k] * 181 / 512;
        if (!k) {
            /* Above 75% MODIFY, replace up to a quarter of one feedback
             * branch with a half-level +3 Hz shift (at the 16 kHz clock).
             * The attenuated branch leaves margin for quadrature error. */
            int32_t haze = smear > 18432 ? smear - 18432 : 0;
            if (haze) {
                int32_t shifted = dr_shift_up(&e->reverb_shift, dr_sat(normalized), 805306u);
                normalized += (shifted / 2 - normalized) * haze / 24576;
            }
        }
        int32_t feed = inject[(k >> 1) & 1u];
        int32_t feedback = decay[row][k] +
            (decay[row + 1u][k] - decay[row][k]) * fraction / 3072;
        line[age & 2047u] = dr_sat((k & 1u ? -feed : feed) + normalized * feedback / 16384);
    }
    /* Keep the repeats audible while bringing up the diffused return. */
    tail /= 3;
    int32_t tap_gain = 32768 - smear;            /* 1.0 -> 0.25 */
    int32_t wash = tail + near;
    int32_t wet = early * tap_gain / 32768 + wash / 24576 * smear + wash % 24576 * smear / 24576;
    e->wet_history[age & (DR_REVERB_HISTORY - 1u)] = dr_sat(wet);
    return wet;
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
    engine->wet_history[engine->wet_delay_write] = engine->params.wet_frozen ?
        (int16_t)echo : dr_sat(input + echo * engine->params.feedback / 32768);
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
    int frozen = engine->params.wet_frozen;
    if (!frozen) {
        engine->wet_history[write] = input;
        engine->slip_write = (write + 1u) & DR_MASK;
        if (engine->slip_filled < DR_CAPACITY) engine->slip_filled++;
    }

    if (engine->slip_next) {
        engine->slip_next--;
    } else {
        uint32_t length = frozen ? engine->slip_length :
            (uint32_t)engine->params.slip_ms * dr_reference_rate(&engine->params) /
            (uint32_t)dr_effect_scale(&engine->params);
        if (length && engine->slip_filled >= length) {
            if (!frozen) {
                engine->slip_start = (write - (length - 1u)) & DR_MASK;
                engine->slip_length = length;
            }
            int32_t pitch = engine->params.slip_pitch;
            uint32_t rate = (uint32_t)semitone_q16[pitch < 0 ? -pitch - 1 : pitch];
            dr_grain *a = &engine->slip_voices[0];
            dr_grain *v = a->age >= a->duration ? a : &engine->slip_voices[1];
            v->phase = ((engine->slip_start + (pitch < 0 ? length - 1u : 0u)) & DR_MASK) << 16;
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

static int32_t dr_wet_tick(dr_engine *e, int16_t input)
{
    int32_t wet = e->params.wet_mode == DR_WET_DELAY ? dr_delay_echo(e, input) :
                  e->params.wet_mode == DR_WET_SLIP ? dr_slip(e, input) :
                  e->params.wet_mode == DR_WET_REVERB ? dr_wet_reverb(e, input) : 0;
    if (e->wet_was_frozen != e->params.wet_frozen) {
        e->wet_transition = e->wet_last - wet;
        e->wet_fade = DR_FREEZE_FADE;
        e->wet_was_frozen = e->params.wet_frozen;
    }
    if (e->wet_fade)
        wet += e->wet_transition * e->wet_fade-- / DR_FREEZE_FADE;
    e->wet_last = wet;
    return wet;
}

static void dr_capture(dr_engine *engine, int16_t captured)
{
    uint32_t bin = engine->write >> 8;
    uint32_t magnitude = (uint32_t)(captured < 0 ? -(int32_t)captured : captured);
    if (!(engine->write & 255u)) engine->peaks[bin] = 0;
    if (magnitude > engine->peaks[bin]) engine->peaks[bin] = (uint16_t)magnitude;
    engine->memory[engine->write] = captured;
    engine->write = (engine->write + 1u) & DR_MASK;
    if (!engine->write) engine->loop_cycles++;
    if (engine->valid < DR_CAPACITY) engine->valid++;
    if (engine->tape_fresh < DR_CAPACITY) engine->tape_fresh++;
}

static uint16_t dr_ramp(uint16_t value, uint16_t target)
{
    return value < target ? value + 1u : value > target ? value - 1u : value;
}

static int32_t dr_reverb_dry_gain(int32_t mix)
{
    return mix <= 16384 ? 32768 : (32767 - mix) * 32768 / 16383;
}

static int32_t dr_reverb_wet_gain(int32_t mix)
{
    return mix >= 16384 ? 32768 : mix * 2;
}

int16_t dr_process(dr_engine *engine, int16_t input)
{
    int shared = engine->params.shared_clock;
    uint32_t mode = engine->params.wet_mode;
    int separate_wet = mode != DR_WET_BASELINE;
    int32_t live_wet = separate_wet ? dr_wet_tick(engine, input) : 0;
    int32_t mix = engine->params.mix;
    int32_t dry_gain = mode == DR_WET_REVERB ? dr_reverb_dry_gain(mix) : 32767 - mix;
    int32_t wet_gain = mode == DR_WET_REVERB ? dr_reverb_wet_gain(mix) : mix;
    int32_t dry = (int32_t)input * dry_gain;
    int tape = engine->params.loop_mode == DR_LOOP_TAPE;
    if ((shared || !tape) && !engine->params.frozen) {
        int16_t captured = input;
        if (!shared && separate_wet && !engine->params.bypass && !engine->params.wet_off)
            captured = dr_sat(mode == DR_WET_REVERB ? dry / 32768 + live_wet * wet_gain / 32768 :
                              (dry + live_wet * mix) / 32768);
        dr_capture(engine, captured);
    }
    int32_t scale = dr_effect_scale(&engine->params);
    uint32_t birth_limit = (shared ? dr_tape_rates[engine->params.tape_clock] : DR_RATE) * 1000u;
    if (!tape && engine->valid) {
        engine->birth_phase += (uint32_t)(engine->params.density * scale);
        if (engine->birth_phase >= birth_limit) {
            engine->birth_phase -= birth_limit;
            dr_birth(engine);
        }
    } else if (!shared && !tape && !separate_wet) {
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
    scan = scan / 1000 * scale + scan % 1000 * scale / 1000;
    engine->source_phase = (engine->source_phase + (uint32_t)scan) & DR_PHASE_MASK;
    if (!shared && separate_wet && !tape) {
        if (engine->params.frozen) {
            if (engine->grain_level < DR_GRAIN_RAMP) engine->grain_level++;
        } else if (engine->grain_level) engine->grain_level--;
        wet = wet * (int32_t)engine->grain_level / (int32_t)DR_GRAIN_RAMP;
    }
    /* Average is bounded by a full-scale grain sample. Sum in sample units
     * for the separate wet path so neither Q15 product sum can overflow. */
    int32_t mixed = mode == DR_WET_REVERB ? dry / 32768 + wet / 8 * wet_gain / 32768 :
                    (dry + wet / 8 * mix) / 32768;
    int32_t effected = separate_wet ? mixed + live_wet * wet_gain / 32768 :
                                     dr_space(engine, mixed);
    engine->wet_level = dr_ramp(engine->wet_level, engine->params.wet_off ? 0 : DR_WET_RAMP);
    if (engine->wet_level != DR_WET_RAMP)
        effected = mixed + (effected - mixed) * engine->wet_level / (int32_t)DR_WET_RAMP;
    if (!shared && mode == DR_WET_REVERB)
        effected += (int32_t)input * (32768 - dry_gain) / 32768 *
                    (DR_WET_RAMP - (int32_t)engine->wet_level) / DR_WET_RAMP;
    return shared ? dr_sat(effected - dry / 32768) :
           engine->params.bypass ? input : dr_sat(effected);
}

uint32_t dr_master_gain(uint32_t adc)
{
    if (adc > 1023u) adc = 1023u;
    return (adc * 32768u + 511u) / 1023u;
}

int32_t dr_gain24(int32_t sample, uint32_t gain)
{
    if (gain > 32768u) gain = 32768u;
    sample = dr_limit(sample, -8388608, 8388607);
    return sample / 32768 * (int32_t)gain + sample % 32768 * (int32_t)gain / 32768;
}

static int dr_clock_input(uint32_t *phase, int32_t *sum, uint32_t rate, int16_t in, int16_t *out)
{
    uint32_t tick = *phase + rate;
    if (tick < DR_CODEC_RATE) {
        *phase = tick;
        *sum += in * (int32_t)rate;
        return 0;
    }
    uint32_t carry = tick - DR_CODEC_RATE;
    *out = (int16_t)((*sum + in * (int32_t)(rate - carry)) / (int32_t)DR_CODEC_RATE);
    *phase = carry;
    *sum = in * (int32_t)carry;
    return 1;
}

int dr_can_overdub(const dr_params *p)
{
    return p->frozen && p->shared_clock && !p->bypass &&
           (p->loop_mode == DR_LOOP_TAPE || p->loop_mode == DR_LOOP_STRETCH);
}

static void dr_tape_dub(dr_engine *e, uint32_t oldest, uint32_t phase,
                        uint32_t length, int32_t step, int16_t input)
{
    if (e->dub_level < DR_TAPE_RAMP) e->dub_level++;
    uint32_t index = phase / DR_CODEC_RATE, frac = phase % DR_CODEC_RATE;
    uint32_t distance = (uint32_t)(step < 0 ? -step : step);
    uint32_t boundary = step < 0 ? frac : DR_CODEC_RATE - frac;
    /* Visit each crossed PCM position once, including at reverse/wrap
     * and when the head skips positions at higher playback rates. */
    for (; step < 0 ? boundary < distance : boundary <= distance; boundary += DR_CODEC_RATE) {
        if (step > 0) index = index + 1u == length ? 0 : index + 1u;
        uint32_t at = (oldest + index) & DR_MASK;
        int32_t mix = e->dub_previous + (input - e->dub_previous) *
                      (int32_t)(boundary * 8192u / distance) / 8192;
        int32_t old = e->memory[at];
        e->memory[at] = dr_sat(old + (mix / 2 - old / 8) * (int32_t)e->dub_level / (int32_t)DR_TAPE_RAMP);
        if (step < 0) index = index ? index - 1u : length - 1u;
    }
}

static uint32_t dr_soft_hop(const dr_engine *e)
{
    uint32_t size = (e->valid * e->params.slice_length + 99u) / 100u;
    if (!e->params.loop_modify) return size * DR_CODEC_RATE;
    uint32_t half = size / 2u;
    return (half ? half : 1u) * DR_CODEC_RATE;
}

static int32_t dr_soft_read(const dr_engine *e, uint32_t oldest, uint32_t position)
{
    uint32_t index = position / DR_CODEC_RATE;
    uint32_t next = index + 1u == e->valid ? 0u : index + 1u;
    int32_t a = e->memory[(oldest + index) & DR_MASK];
    int32_t b = e->memory[(oldest + next) & DR_MASK];
    return a + (b - a) * (int32_t)((position % DR_CODEC_RATE) >> 1) / (int32_t)DR_RATE;
}

static uint32_t dr_soft_position(uint32_t anchor, uint32_t age, int reverse, uint32_t span)
{
    return reverse ? (anchor + span - age % span) % span : (anchor + age % span) % span;
}

/* Source advance per output hop, in twelfths. Keep noon parked and put
 * the documented moving ratios within reach on either side of it. */
static int32_t dr_stretch_step(uint32_t hop, int32_t modify)
{
    int32_t position = modify < 0 ? -modify : modify;
    int32_t speed = !position ? 0 : position <= 4 ? 3 : position <= 9 ? 6 :
                    position < 16 ? 8 : 12;
    int32_t step = (int32_t)(hop / 12u) * speed + (int32_t)(hop % 12u) * speed / 12;
    return modify < 0 ? -step : step;
}

static int32_t dr_stretch_weight(uint32_t age, uint32_t overlap)
{
    /* First half of a Hann window in Q12. */
    static const uint16_t hann[] = {
        0, 39, 156, 345, 600, 910, 1264, 1648, 2048,
        2448, 2832, 3186, 3496, 3751, 3940, 4057, 4096,
    };
    age >>= 10;
    overlap >>= 10;
    if (age >= overlap) return 4096;
    uint32_t ratio = age * 4096u / overlap;
    uint32_t i = ratio >> 8;
    return hann[i] + (int32_t)((hann[i + 1u] - hann[i]) * (ratio & 255u) / 256u);
}

static int32_t dr_soft_stretch(dr_engine *e, uint32_t oldest)
{
    uint32_t span = e->valid * DR_CODEC_RATE;
    if (!e->soft_hop) {
        e->soft_hop = e->soft_old_age = dr_soft_hop(e);
        e->soft_age = 0;
        e->soft_head = (e->slice_start % e->valid) * DR_CODEC_RATE;
        /* Start both reads in phase so engaging Stretch doesn't start with a dip. */
        e->soft_old_head = dr_soft_position(e->soft_head, e->soft_old_age, 1, span);
    }
    /* Every grain reads forward at unity. MODIFY only decides how far the
     * next grain's position moves through the loop; negative values walk
     * the grain order backwards while the audio itself keeps playing
     * forward. */
    uint32_t now = dr_soft_position(e->soft_head, e->soft_age, 0, span);
    uint32_t old = dr_soft_position(e->soft_old_head, e->soft_old_age + e->soft_age, 0, span);
    uint32_t overlap = e->soft_hop;
    /* A held slice should repeat as a phrase, not blend its two halves.
     * Limit the overlap to the seam when successive anchors are identical. */
    if (e->soft_head == e->soft_old_head && overlap > 32u * DR_CODEC_RATE)
        overlap = 32u * DR_CODEC_RATE;
    int32_t weight = dr_stretch_weight(e->soft_age, overlap);
    int32_t a = dr_soft_read(e, oldest, old), b = dr_soft_read(e, oldest, now);
    int32_t out = (a * (4096 - weight) + b * weight) / 4096;
    int32_t modify = e->params.loop_modify;
    int32_t step = dr_stretch_step(e->soft_hop, modify);
    uint32_t hop = e->soft_hop, half = hop / 2u;
    uint32_t rate = dr_tape_rates[e->params.tape_clock];
    /* Spawn interleaved grains at the midpoint. Once born their read heads
     * never jump when LENGTH or MODIFY moves. Ramp the extra pair out of
     * the blend at noon and at the transparent forward endpoint. */
    int dense = modify && modify != 16 && hop >= 2u * DR_CODEC_RATE;
    if (!e->stretch_mid_started && e->soft_age >= half) {
        e->stretch_mid_started = 1;
        if (dense) {
            uint32_t next = dr_soft_position(e->soft_head,
                (uint32_t)(step < 0 ? -step : step) / 2u, step < 0, span);
            uint32_t age = e->soft_age - half;
            if (e->stretch_mid_overlap) {
                e->stretch_mid_old_head = e->stretch_mid_head;
                e->stretch_mid_old_age = e->stretch_mid_age - age;
            } else {
                e->stretch_mid_old_head = next;
                e->stretch_mid_old_age = 0;
            }
            e->stretch_mid_overlap = half;
            e->stretch_mid_head = next;
            e->stretch_mid_age = age;
        }
    }
    if (e->stretch_mid_overlap) {
        if (dense && e->stretch_mid_level < 128u) e->stretch_mid_level++;
        else if (!dense && e->stretch_mid_level) e->stretch_mid_level--;
        if (e->stretch_mid_level) {
            uint32_t age = e->stretch_mid_age;
            int32_t w = dr_stretch_weight(age, e->stretch_mid_overlap);
            uint32_t m = dr_soft_position(e->stretch_mid_head, age, 0, span);
            int32_t y = dr_soft_read(e, oldest, m), x = y;
            if (w < 4096) {
                m = dr_soft_position(e->stretch_mid_old_head, e->stretch_mid_old_age + age, 0, span);
                x = dr_soft_read(e, oldest, m);
            }
            int32_t extra = (x * (4096 - w) + y * w) / 4096;
            out += (extra - out) * (int32_t)e->stretch_mid_level / 256;
            e->stretch_mid_age = age + rate;
        } else {
            e->stretch_mid_overlap = 0;
        }
    }
    e->tape_phase = weight < 2048 ? old : now;
    e->soft_age += rate;
    if (e->soft_age >= e->soft_hop) {
        e->soft_age -= e->soft_hop;
        e->stretch_mid_started = 0;
        e->soft_old_head = e->soft_head;
        /* At noon the anchor stays fixed, but overlap still smooths the
         * repeat. At maximum the two reads align exactly. */
        e->soft_old_age = e->soft_hop;
        e->soft_head = dr_soft_position(e->soft_head,
                                        (uint32_t)(step < 0 ? -step : step), step < 0, span);
        e->soft_hop = dr_soft_hop(e); /* Apply LENGTH at the next grain boundary. */
        e->loop_cycles++;
    }
    return out;
}

/* The move the Env slice window makes at its next boundary: hold the slice
 * while the input is above its threshold, or advance one whole window. */
static int32_t dr_slice_step(dr_engine *e, uint32_t size)
{
    uint32_t threshold = (uint32_t)(17 - e->params.loop_modify) * 480u;
    return e->env_envelope < threshold ? (int32_t)size : 0;
}

static int32_t dr_tape_play(dr_engine *e, int32_t input)
{
    if (!e->tape_span) return 0;
    if (e->tape_rising) {
        if (e->tape_level < DR_TAPE_RAMP) e->tape_level++;
    } else if (e->tape_level) {
        e->tape_level--;
    } else {
        return 0;
    }
    uint32_t oldest = (e->write - e->valid) & DR_MASK;
    if (e->params.loop_mode == DR_LOOP_STRETCH) {
        int32_t value = dr_soft_stretch(e, oldest);
        /* Follow the louder primary read head, one local forward step at
         * a time. Do not write across a jump or stamp into all four grains. */
        if (e->params.overdub)
            dr_tape_dub(e, oldest, e->tape_phase, e->valid,
                        dr_tape_rates[e->params.tape_clock], (int16_t)(input / 256));
        e->dub_previous = (int16_t)(input / 256);
        return value * (int32_t)e->tape_level / (int32_t)DR_TAPE_RAMP;
    }
    if (e->params.loop_mode == DR_LOOP_ENV) {
        uint32_t size = (e->valid * e->params.slice_length + 99u) / 100u;
        uint32_t span = size * DR_CODEC_RATE;
        uint32_t index = e->slice_phase / DR_CODEC_RATE % size;
        uint32_t start = e->slice_start % e->valid;
        uint32_t frac = e->slice_phase % DR_CODEC_RATE;
        /* Plan the next move one sample early so the final interpolation of a
         * period can aim where playback really continues: straight through
         * the capture when the window advances, back to its own start when
         * the slice holds. */
        if (index + 1u == size) e->slice_plan = dr_slice_step(e, size);
        uint32_t after = index + 1u == size && e->slice_plan == 0 ? 0u : index + 1u;
        int32_t a = e->memory[(oldest + (start + index) % e->valid) & DR_MASK];
        int32_t b = e->memory[(oldest + (start + after) % e->valid) & DR_MASK];
        int32_t value = a + (b - a) * (int32_t)(frac >> 1) / (int32_t)DR_RATE;
        e->slice_phase = e->slice_phase % span + dr_tape_rates[e->params.tape_clock];
        uint32_t magnitude = (uint32_t)(input < 0 ? -input : input) / 256u;
        if (magnitude >= e->env_envelope) e->env_envelope = magnitude;
        else e->env_envelope -= (e->env_envelope + 511u) / 512u;
        if (e->slice_phase >= span) {
            e->slice_phase %= span;
            e->slice_start = (uint32_t)(((int32_t)(start + e->valid) + e->slice_plan) %
                                         (int32_t)e->valid);
            e->loop_cycles++;
        }
        e->tape_phase = ((e->slice_start + e->slice_phase / DR_CODEC_RATE) % e->valid) * DR_CODEC_RATE;
        return value * (int32_t)e->tape_level / (int32_t)DR_TAPE_RAMP;
    }
    uint32_t index = e->tape_phase / DR_CODEC_RATE;
    uint32_t frac = e->tape_phase - index * DR_CODEC_RATE;
    uint32_t next = e->tape_phase - frac + DR_CODEC_RATE == e->tape_span ? 0 : index + 1u;
    int32_t a = e->memory[(oldest + index) & DR_MASK];
    int32_t b = e->memory[(oldest + next) & DR_MASK];
    if (e->params.overdub)
        dr_tape_dub(e, oldest, e->tape_phase, e->tape_span / DR_CODEC_RATE,
                    e->tape_step, (int16_t)(input / 256));
    e->dub_previous = (int16_t)(input / 256);
    int32_t phase = (int32_t)e->tape_phase + e->tape_step;
    if (phase < 0 || phase >= (int32_t)e->tape_span) {
        e->loop_cycles++;
        phase %= (int32_t)e->tape_span;
        if (phase < 0) phase += (int32_t)e->tape_span;
    }
    e->tape_phase = (uint32_t)phase;
    int32_t sample = a + (b - a) * (int32_t)(frac >> 1) / (int32_t)DR_RATE;
    return sample * (int32_t)e->tape_level / (int32_t)DR_TAPE_RAMP;
}

static int32_t dr_tape_dry_restore(const dr_engine *e)
{
    /* With no return audible, MIX must not turn the live input down. */
    uint32_t wet = e->wet_level * (DR_TAPE_RAMP / DR_WET_RAMP);
    uint32_t active = wet > e->tape_level ? wet : e->tape_level;
    return e->params.mix * (int32_t)(DR_TAPE_RAMP - active) / (int32_t)DR_TAPE_RAMP;
}

static int32_t dr_mix24(int32_t input, int32_t gain)
{
    return input / 32768 * gain + input % 32768 * gain / 32768;
}

/* Live input gain is shared by the monitor and the retrospective write bus. */
static int32_t dr_routed_dry_gain(const dr_engine *e, const dr_audio *a)
{
    int32_t mix = e->params.mix;
    if (e->params.wet_mode == DR_WET_REVERB) {
        int32_t dry = dr_reverb_dry_gain(mix);
        int32_t wet_input = a->route_input * e->wet_level / DR_WET_RAMP;
        return dry + (32768 - dry) * ((int32_t)DR_TAPE_RAMP - wet_input) / DR_TAPE_RAMP;
    }
    int32_t dry = 32767 - mix + dr_tape_dry_restore(e);
    /* Loop-only leaves the instrument clean. */
    return dry + (32767 - dry) * ((int32_t)DR_TAPE_RAMP - a->route_input) *
                 e->wet_level / (int32_t)(DR_TAPE_RAMP * DR_WET_RAMP);
}

static int16_t dr_routed_tape_tick(dr_engine *e, const dr_audio *a, int16_t dry, int32_t tape)
{
    int16_t feed = dr_sat(((int32_t)dry * a->route_input + tape * a->route_loop) /
                          (int32_t)DR_TAPE_RAMP);
    int32_t wet = e->params.wet_mode == DR_WET_BASELINE ?
                  dr_space(e, feed) - feed : dr_wet_tick(e, feed);
    e->wet_level = dr_ramp(e->wet_level, e->params.wet_off ? 0 : DR_WET_RAMP);
    int16_t tail = dr_sat(wet * e->wet_level / (int32_t)DR_WET_RAMP);
    /* Only Listening prints effects. Overdub takes clean input in dr_tape_play. */
    if (!e->params.frozen) {
        int16_t recorded = dry;
        if (!e->params.bypass && !e->params.wet_off && e->params.mix) {
            int32_t mix = e->params.mix;
            int32_t wet_gain = e->params.wet_mode == DR_WET_REVERB ? dr_reverb_wet_gain(mix) : mix;
            recorded = dr_sat(dry * dr_routed_dry_gain(e, a) / 32768 + tail * wet_gain / 32768);
        }
        dr_capture(e, recorded);
    }
    return tail;
}

static int32_t dr_stretch_side(dr_audio *audio, const dr_params *p, uint32_t rate,
                              int32_t direct, int32_t wet_gain)
{
    audio->spread_level = dr_ramp(audio->spread_level, p->miso && p->spread ? DR_TAPE_RAMP : 0);
    if (!audio->spread_level) {
        audio->spread_phase = 0;
        return 0;
    }
    /* Smooth bipolar sweep, starting at center. MODIFY sets rate, not
     * direction; one octave down on CLOCK also halves the pan speed. */
    uint32_t phase = audio->spread_phase;
    int32_t modify = p->loop_modify;
    audio->spread_phase += rate * (uint32_t)(8 + (modify < 0 ? -modify : modify)) / 8u;
    uint32_t x = (phase >> 19) & 4095u;
    int32_t pan = (int32_t)(x * (4096u - x) >> 10);
    if (phase >> 31) pan = -pan;
    /* Complementary gains: before clipping the L/R average remains the
     * mono mix. Only the direct loop gets a side signal, not the mono Wet
     * return (which may contain live-input tails even after a route change). */
    int32_t side_gain = pan * 6 * audio->spread_level / (int32_t)DR_TAPE_RAMP;
    return dr_mix24(direct * wet_gain / 32768 * 256, side_gain);
}

dr_frame dr_audio_frame(dr_audio *audio, dr_engine *engine, int32_t input,
                        uint32_t gain, int granular)
{
    input = dr_limit(input, -8388608, 8388607);
    int32_t output = input;
    if (granular) {
        if (audio->shared != engine->params.shared_clock) {
            *audio = (dr_audio){.shared = engine->params.shared_clock, .route_input = DR_TAPE_RAMP};
        }
        if (audio->shared) {
            int16_t sample;
            int is_tape = engine->params.loop_mode != DR_LOOP_GRAINS;
            int playing = is_tape && engine->params.frozen && engine->tape_span;
            int32_t tape = 0;
            if (is_tape) {
                if (playing) tape = dr_tape_play(engine, input);
                uint8_t route = playing ? engine->params.routing : DR_ROUTE_INPUT;
                audio->route_input = dr_ramp(audio->route_input, route == DR_ROUTE_LOOP ? 0 : DR_TAPE_RAMP);
                audio->route_loop = dr_ramp(audio->route_loop, route == DR_ROUTE_INPUT ? 0 : DR_TAPE_RAMP);
            } else {
                audio->route_input = DR_TAPE_RAMP;
                audio->route_loop = 0;
            }
            uint32_t rate = dr_tape_rates[engine->params.tape_clock];
            if (engine->reset_clock_input) {
                audio->shared_phase = 0;
                audio->shared_sum = 0;
                engine->reset_clock_input = 0;
            }
            if (dr_clock_input(&audio->shared_phase, &audio->shared_sum, rate,
                               (int16_t)(input / 256), &sample)) {
                audio->previous = audio->current;
                audio->current = is_tape ? dr_routed_tape_tick(engine, audio, sample, tape) :
                                           dr_process(engine, sample);
            }
            int32_t wet = audio->previous + (audio->current - audio->previous) *
                          (int32_t)(audio->shared_phase >> 1) / (int32_t)DR_RATE;
            int32_t side = 0;
            if (!engine->params.bypass) {
                int32_t mix = engine->params.mix;
                int32_t dry = 32767 - mix;
                int reverb = engine->params.wet_mode == DR_WET_REVERB;
                if (is_tape) {
                    /* Routing through Wet replaces the direct loop. */
                    int32_t wet_loop = audio->route_loop * engine->wet_level / (int32_t)DR_WET_RAMP;
                    int32_t direct = tape * ((int32_t)DR_TAPE_RAMP - wet_loop) / (int32_t)DR_TAPE_RAMP;
                    int32_t wet_gain = reverb ? dr_reverb_wet_gain(mix) : mix;
                    wet = (wet + direct) * wet_gain / 32768;
                    dry = dr_routed_dry_gain(engine, audio);
                    if (playing && engine->params.loop_mode == DR_LOOP_STRETCH)
                        side = dr_stretch_side(audio, &engine->params, rate, direct, wet_gain);
                } else if (reverb) {
                    dry = dr_reverb_dry_gain(mix);
                    int32_t wet_input = DR_TAPE_RAMP * engine->wet_level / DR_WET_RAMP;
                    dry += (32768 - dry) * ((int32_t)DR_TAPE_RAMP - wet_input) / DR_TAPE_RAMP;
                }
                output = dr_mix24(input, dry) + wet * 256;
            }
            if (!playing || engine->params.loop_mode != DR_LOOP_STRETCH || engine->params.bypass) {
                audio->spread_phase = 0;
                audio->spread_level = 0;
            }
            if (side) return (dr_frame){dr_gain24(output + side, gain), dr_gain24(output - side, gain)};
            output = dr_gain24(output, gain);
            return (dr_frame){output, output};
        }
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
            int16_t sample;
            if (engine->params.frozen) {
                int32_t mix = engine->params.mix;
                int32_t gain = engine->params.wet_mode == DR_WET_REVERB ? dr_reverb_wet_gain(mix) : mix;
                wet = dr_sat(wet + dr_tape_play(engine, input) * gain / 32768);
            }
            else if (dr_clock_input(&engine->tape_tick, &engine->tape_sum,
                                    dr_tape_rates[engine->params.tape_clock],
                                    (int16_t)(input / 256), &sample))
                dr_capture(engine, sample);
        }
        if (!engine->params.bypass) {
            output = wet * 256;
            if (engine->params.loop_mode == DR_LOOP_TAPE && engine->params.wet_mode != DR_WET_REVERB)
                output += dr_mix24(input, dr_tape_dry_restore(engine));
        }
        audio->phase ^= 1u;
    }
    output = dr_gain24(output, gain);
    return (dr_frame){output, output};
}

int32_t dr_audio_sample(dr_audio *audio, dr_engine *engine, int32_t input,
                        uint32_t gain, int granular)
{
    return dr_audio_frame(audio, engine, input, gain, granular).left;
}
