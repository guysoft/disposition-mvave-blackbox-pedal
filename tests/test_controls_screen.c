/* SPDX-License-Identifier: GPL-3.0-only */
#include "../firmware/ui/pedal_view.h"
#include "../firmware/boards/blackbox/battery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static dr_engine engine;
static uint16_t guarded[240u * 240u + 2u];
static void press(dc_state *state, uint32_t key)
{
    for (uint32_t i = 0; i < 11; i++) dc_tick(state, (uint16_t)(1u << key), 0);
    for (uint32_t i = 0; i < 11; i++) dc_tick(state, 0, 0);
}

static void test_menu(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    state.passthrough = 1; /* All rows remain read-only on the passthrough build. */
    press(&state, DC_HOME);
    assert(state.view == DC_PEDAL_VIEW);
    press(&state, DC_CAB);
    assert(state.selected == DR_SPRAY);
    dc_tick(&state, 0, 2);
    dr_params saved = state.params;
    ds_view snapshot = {0};
    ds_snapshot(&snapshot, &engine);
    uint16_t *pixels = guarded + 1;

    /* Holding HOME only advances once; an encoder step during entry is ignored. */
    for (uint32_t i = 0; i < 40; i++)
        dc_tick(&state, 1u << DC_HOME, i >= 10 ? 1 : 0);
    assert(state.view == DC_SWITCHES_VIEW);
    assert(state.switch_row == 0);
    for (uint32_t i = 0; i < 11; i++) dc_tick(&state, 0, 0);

    for (uint32_t page = DC_SWITCHES_VIEW; page <= DC_DIPS_VIEW; page++) {
        assert(state.view == page);
        if (page == DC_DIPS_VIEW) {
            assert(!dc_tick(&state, 0, INT32_MAX));
            press(&state, DC_PUSH);
            assert(!memcmp(&state.params, &saved, sizeof saved));
            pv_draw_panel(pixels, &snapshot, &state, state.passthrough);
            assert(pixels[104 * 240 + 12] == 0x20fd);
            press(&state, DC_HOME);
            continue;
        }
        uint32_t rows = DC_SWITCH_ROWS;
        uint8_t *cursor = &state.switch_row;
        assert(!dc_tick(&state, 0, -1));
        assert(dc_tick(&state, 0, INT32_MAX) && *cursor == rows - 1);
        assert(!dc_tick(&state, 0, 1));
        assert(dc_tick(&state, 0, INT32_MIN) && *cursor == 0);
        for (uint32_t row = 0; row < rows; row++) {
            assert(*cursor == row);
            press(&state, DC_PUSH);
            assert(*cursor == row && !state.wet_picker);
            press(&state, DC_FX);
            assert(state.selected == DR_SPRAY);
            assert(!memcmp(&state.params, &saved, sizeof saved));
            pv_draw_panel(pixels, &snapshot, &state, state.passthrough);
            assert(pixels[(25 + 30 * row) * 240 + 8] == 0xf69f);
            assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
            if (row + 1 < rows) assert(dc_tick(&state, 0, 1));
        }
        assert(dc_tick(&state, 0, 1 - (int32_t)(rows - 1)) && *cursor == 1);
        press(&state, DC_LEFT);
        press(&state, DC_RIGHT);
        assert(state.params.bypass && state.params.frozen);
        press(&state, DC_LEFT);
        press(&state, DC_RIGHT);
        assert(!memcmp(&state.params, &saved, sizeof saved));
        press(&state, DC_HOME);
    }
    assert(state.view == DC_ADVANCED_VIEW && state.selected == DR_SPRAY);
    assert(!memcmp(&state.params, &saved, sizeof saved));
    press(&state, DC_HOME);
    press(&state, DC_HOME);
    assert(state.view == DC_SWITCHES_VIEW && state.switch_row == 1);
    press(&state, DC_HOME);
    assert(state.view == DC_DIPS_VIEW);
}

static void test_wet_mode(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    press(&state, DC_HOME);
    press(&state, DC_HOME);
    assert(state.view == DC_SWITCHES_VIEW && state.params.wet_mode == DR_WET_BASELINE);
    assert(dc_tick(&state, 0, 1) && state.switch_row == 1);
    press(&state, DC_PUSH);
    assert(state.switch_row == 1 && !state.wet_picker);
    assert(dc_tick(&state, 0, -1) && state.switch_row == DC_WET_ROW);
    press(&state, DC_PUSH);
    assert(state.wet_picker && state.wet_choice == DR_WET_BASELINE);
    assert(dc_tick(&state, 0, 1) && state.wet_choice == DR_WET_DELAY);
    assert(state.params.wet_mode == DR_WET_BASELINE);
    ds_view view = {.params = state.params};
    pv_draw_panel(guarded + 1, &view, &state, 0);
    assert((guarded + 1)[96 * 240 + 8] == 0xf69f);
    assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
    press(&state, DC_HOME);
    assert(state.view == DC_SWITCHES_VIEW && !state.wet_picker);
    assert(state.params.wet_mode == DR_WET_BASELINE);
    press(&state, DC_PUSH);
    assert(state.wet_picker && state.wet_choice == DR_WET_BASELINE);
    assert(dc_tick(&state, 0, 1) && state.wet_choice == DR_WET_DELAY);
    press(&state, DC_PUSH);
    assert(!state.wet_picker && state.params.wet_mode == DR_WET_DELAY);
    press(&state, DC_HOME);
    press(&state, DC_HOME);
    press(&state, DC_HOME);
    assert(state.view == DC_PEDAL_VIEW);
    press(&state, DC_FX);
    assert(dc_parameter(&state.params, state.selected) == DR_DELAY_TIME);
    dc_tick(&state, 0, 1);
    assert(state.params.delay_ms == 190 && state.params.delay == engine.params.delay);
    press(&state, DC_DLY);
    assert(dc_parameter(&state.params, state.selected) == DR_DELAY_FEEDBACK);
    dc_tick(&state, 0, 64);
    assert(state.params.feedback == 32768 && state.params.reverb == engine.params.reverb);
    view.params = state.params;
    pv_draw_panel(guarded + 1, &view, &state, 0);
    assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
    char text[24];
    dc_value(text, &state.params, DR_DELAY_FEEDBACK);
    assert(!strcmp(text, "100%"));
    press(&state, DC_HOME);
    press(&state, DC_PUSH);
    assert(state.wet_picker && state.wet_choice == DR_WET_DELAY);
    assert(dc_tick(&state, 0, -1) && state.params.wet_mode == DR_WET_DELAY);
    press(&state, DC_PUSH);
    assert(!state.wet_picker && state.params.wet_mode == DR_WET_BASELINE);
    assert(state.params.delay_ms == 190 && state.params.feedback == 32768);
    assert(dc_parameter(&state.params, state.selected) == DR_REVERB);
}

static void test_dial_positions(void)
{
    dr_params p = engine.params;
    p.shared_clock = 1;
    int last = -1;
    for (uint32_t i = 0; i < DR_TAPE_CLOCKS; i++) {
        p.tape_clock = (uint8_t)i;
        int pos = pv_dial_position(DR_CLOCK, &p);
        assert(pos > last && pos <= 128);
        if (dr_tape_rates[i] == 6000) assert(pos == 64);
        else assert(pos != 64);
        last = pos;
    }
    assert(last == 128);
    p.tape_speed = 4;
    assert(pv_dial_position(DR_TAPE_SPEED, &p) == 64);
    p.tape_speed = 5;
    assert(pv_dial_position(DR_TAPE_SPEED, &p) > 64);
    p.tape_clock = 0;
    ds_view view = {.params = p};
    const uint16_t pointer = 0x5def, red = 0x86f9; /* LCD wire order */
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(guarded[1 + 117 * 240 + 110] == pointer);
    uint16_t bevel = guarded[1 + 97 * 240 + 113];
    view.params.tape_clock = 5;
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(guarded[1 + 93 * 240 + 120] == pointer); /* straight up at 12K */
    assert(guarded[1 + 95 * 240 + 104] == 0x0aff); /* Tile behind the knob. */
    assert(guarded[1 + 107 * 240 + 120] == 0x33d3); /* Plum hub, not recolored. */
    assert(guarded[1 + 117 * 240 + 110] != pointer);
    view.params.tape_clock = DR_TAPE_CLOCKS - 1;
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(guarded[1 + 117 * 240 + 130] == pointer);
    assert(guarded[1 + 97 * 240 + 113] == bevel);
    assert(guarded[1 + 202 * 240 + 47] == 0xff27);
    assert(guarded[1 + 202 * 240 + 193] != red);
    view.params.wet_off = 1;
    view.loop_pulse = 1;
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(guarded[1 + 202 * 240 + 47] != 0xff27);
    assert(guarded[1 + 202 * 240 + 193] == red);
    view.params.frozen = 1;
    pv_draw(guarded + 1, &view, DR_CLOCK);
    uint16_t repeat_halo = guarded[1 + 202 * 240 + 200];
    view.loop_pulse = 0;
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(guarded[1 + 202 * 240 + 193] == red);
    assert(guarded[1 + 202 * 240 + 200] != repeat_halo);
    assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
}

static unsigned battery_fill(uint16_t color)
{
    unsigned count = 0;
    for (unsigned x = 82; x < 145; x++)
        count += guarded[1 + 17 * 240 + x] == color;
    return count;
}

static void test_battery(void)
{
    uint32_t mv = 0;
    assert(db_battery_percent(&mv, -1) == 0 && mv == 0);
    assert(db_battery_percent(&mv, 0) == 0 && mv == 0);
    assert(db_battery_percent(&mv, 1024) == 0 && mv == 0);
    assert(db_battery_percent(&mv, 500) == 1);
    unsigned first = db_battery_percent(&mv, 650);
    assert(first > 1 && first < 50);
    unsigned last = first;
    for (unsigned i = 0; i < 24; i++) {
        unsigned current = db_battery_percent(&mv, 650);
        assert(current >= last);
        last = current;
    }
    assert(last == 101);

    ds_view view = {.params = engine.params};
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(battery_fill(0x28fe) == 0 && battery_fill(0xb76f) == 0 && battery_fill(0xbe07) == 0);
    view.battery = 13;
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(battery_fill(0x28fe) == 1);
    view.battery = 88;
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(battery_fill(0xb76f) == 11);
    view.battery = 101;
    view.battery_usb = 1;
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(battery_fill(0xbe07) == 8);
    view.battery = 0; /* USB indication does not depend on a valid ADC read. */
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(battery_fill(0xbe07) == 8);
    view.battery_usb = 0;
    pv_draw(guarded + 1, &view, DR_CLOCK);
    assert(battery_fill(0xbe07) == 0);
    assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
}

static void test_simultaneous_stomps(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    for (uint32_t i = 0; i < 32; i++)
        dc_tick(&state, (1u << DC_LEFT) | (1u << DC_RIGHT), 0);
    assert(!state.params.wet_off && !state.params.frozen);
    for (uint32_t i = 0; i < 11; i++) dc_tick(&state, 0, 0);
    assert(state.params.wet_off && state.params.frozen && !state.params.bypass);
}

static void wet_press(dc_state *state, unsigned ms)
{
    for (unsigned i = 0; i < ms; i++) dc_tick(state, 1u << DC_LEFT, 0);
}

static void wet_release(dc_state *state)
{
    for (unsigned i = 0; i < 11; i++) dc_tick(state, 0, 0);
}

static void test_wet_freeze_gestures(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    dc_set_wet_mode(&state, DR_WET_REVERB);
    wet_press(&state, DC_TAP_MAX + 30);
    wet_release(&state);
    assert(!state.params.wet_off && !state.params.wet_frozen);
    wet_press(&state, 2 * DC_WET_HOLD);
    assert(state.params.wet_frozen && !state.params.frozen && !state.params.wet_off);
    wet_release(&state);
    assert(!state.params.wet_frozen && !state.params.wet_off);
    state.latch = 1;
    wet_press(&state, DC_WET_HOLD + 20);
    wet_release(&state);
    assert(state.params.wet_frozen);
    wet_press(&state, 2 * DC_WET_HOLD);
    wet_release(&state);
    assert(!state.params.wet_frozen && !state.params.wet_off);
    wet_press(&state, DC_WET_HOLD + 20);
    wet_release(&state);
    press(&state, DC_LEFT);
    assert(!state.params.wet_frozen && state.params.wet_off);
    wet_press(&state, DC_WET_HOLD + 20);
    wet_release(&state);
    assert(!state.params.wet_frozen && state.params.wet_off);
    press(&state, DC_LEFT);
    wet_press(&state, DC_WET_HOLD + 20);
    wet_release(&state);
    dc_set_wet_mode(&state, DR_WET_SLIP);
    assert(!state.params.wet_frozen && !state.params.wet_off);
    state.latch = 0;
    wet_press(&state, DC_WET_HOLD + 20);
    state.confirm_ms = DC_CONFIRM_MS;
    wet_release(&state);
    assert(!state.params.wet_frozen && !state.params.wet_off && state.confirm_ms);
}

static void test_overdub_gesture(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    state.params.shared_clock = 1;
    state.params.loop_mode = DR_LOOP_TAPE;
    const uint16_t right = 1u << DC_RIGHT;
    for (unsigned i = 0; i < DC_DUB_HOLD + 20; i++) dc_tick(&state, right, 0);
    for (unsigned i = 0; i < 11; i++) dc_tick(&state, 0, 0);
    assert(!state.params.frozen && !state.params.overdub);
    press(&state, DC_RIGHT);
    assert(state.params.frozen && !state.params.overdub);
    for (unsigned i = 0; i < DC_DUB_HOLD + 20; i++) dc_tick(&state, right, 0);
    assert(state.params.frozen && state.params.overdub);
    for (unsigned i = 0; i < 11; i++) dc_tick(&state, 0, 0);
    assert(state.params.frozen && !state.params.overdub);
    assert(dc_tick(&state, DC_VIRTUAL_DUB, 0) && state.params.overdub);
    assert(dc_tick(&state, 0, 0) && !state.params.overdub);
    press(&state, DC_RIGHT);
    assert(state.confirm_ms && state.params.frozen && !state.params.overdub);
    press(&state, DC_LEFT);
    assert(!state.params.frozen && !state.params.overdub);
}

static void test_stretch_latch(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    state.params.shared_clock = 1;
    state.params.loop_mode = DR_LOOP_STRETCH;
    press(&state, DC_RIGHT);
    for (unsigned i = 0; i < DC_DUB_HOLD + 20; i++) dc_tick(&state, 1u << DC_RIGHT, 0);
    assert(state.params.overdub);
    for (unsigned i = 0; i < 11; i++) dc_tick(&state, 0, 0);
    assert(!state.params.overdub && state.params.frozen);
    state.view = DC_DIPS_VIEW;
    press(&state, DC_PUSH);
    assert(state.latch);
    for (unsigned pass = 0; pass < 3; pass++) {
        for (unsigned i = 0; i < 2u * DC_DUB_HOLD; i++) dc_tick(&state, 1u << DC_RIGHT, 0);
        for (unsigned i = 0; i < 11; i++) dc_tick(&state, 0, 0);
        assert(state.params.overdub == !(pass & 1u));
        assert(state.params.frozen);
    }
    press(&state, DC_RIGHT);
    assert(state.confirm_ms && state.params.frozen);
    press(&state, DC_LEFT);
    assert(!state.params.frozen && !state.params.overdub && !state.overdub_latched);
}

static void hold_capture(dc_state *state, uint32_t ms)
{
    for (uint32_t i = 0; i < ms; i++) dc_tick(state, (uint16_t)(1u << DC_RIGHT), 0);
    for (uint32_t i = 0; i < 11; i++) dc_tick(state, 0, 0);
}

static void test_overdub_dead_zone(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    state.params.shared_clock = 1;
    state.params.loop_mode = DR_LOOP_STRETCH;
    press(&state, DC_RIGHT);
    assert(state.params.frozen && !state.params.overdub);
    /* A hold released between the tap window and the overdub threshold
     * is an aborted overdub: it must not release the held loop. */
    hold_capture(&state, DC_TAP_MAX + 100);
    assert(state.params.frozen && !state.params.overdub);
    /* The full hold still engages overdub while it is held... */
    for (uint32_t i = 0; i < DC_DUB_HOLD + 20; i++)
        dc_tick(&state, (uint16_t)(1u << DC_RIGHT), 0);
    assert(state.params.frozen && state.params.overdub);
    /* ...and releasing it keeps the loop. */
    for (uint32_t i = 0; i < 11; i++) dc_tick(&state, 0, 0);
    assert(state.params.frozen && !state.params.overdub);
    /* Once overdubbed, a quick tap asks before releasing the loop. */
    press(&state, DC_RIGHT);
    assert(state.confirm_ms && state.params.frozen);
    press(&state, DC_LEFT);
    assert(!state.params.frozen && !state.params.overdub);
}

static void test_latch_survives_env(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    state.params.shared_clock = 1;
    state.params.loop_mode = DR_LOOP_STRETCH;
    press(&state, DC_RIGHT);
    state.latch = 1; /* As the DIPs page would set it. */
    hold_capture(&state, DC_DUB_HOLD + 20);
    assert(state.params.frozen && state.params.overdub);
    /* Env cannot overdub: it pauses, but the latch survives the transit. */
    state.params.loop_mode = DR_LOOP_ENV;
    dc_tick(&state, 0, 0);
    assert(!state.params.overdub && state.overdub_latched);
    state.params.loop_mode = DR_LOOP_STRETCH;
    dc_tick(&state, 0, 0);
    assert(state.params.overdub);
    /* Releasing the loop clears the latch. */
    press(&state, DC_RIGHT);
    assert(state.confirm_ms && state.params.overdub);
    press(&state, DC_LEFT);
    assert(!state.params.frozen && !state.params.overdub && !state.overdub_latched);
    /* A long hold from listening still captures and overdubs nothing. */
    hold_capture(&state, DC_DUB_HOLD + 60);
    assert(!state.params.frozen && !state.params.overdub && !state.overdub_latched);
    press(&state, DC_RIGHT);
    assert(state.params.frozen && !state.params.overdub);
}

static void test_layered_release(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    state.params.shared_clock = 1;
    state.params.loop_mode = DR_LOOP_STRETCH;
    press(&state, DC_RIGHT);
    press(&state, DC_RIGHT);
    assert(!state.confirm_ms && !state.params.frozen);
    press(&state, DC_RIGHT);
    hold_capture(&state, DC_DUB_HOLD + 20);
    assert(state.loop_layered && !state.params.overdub);
    press(&state, DC_RIGHT);
    assert(state.confirm_ms == DC_CONFIRM_MS && state.params.frozen);

    guarded[0] = guarded[240u * 240u + 1u] = 0xface;
    for (state.view = 0; state.view < DC_VIEWS; state.view++) {
        pv_draw_panel(guarded + 1, &(ds_view){0}, &state, 0);
        assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
        assert(guarded[1 + 239 * 240] == 0x0078);
        assert(guarded[1 + 239 * 240 + 239] == 0x2603);
    }
    state.view = DC_PEDAL_VIEW;

    press(&state, DC_RIGHT);
    assert(!state.confirm_ms && state.params.frozen);
    press(&state, DC_RIGHT);
    press(&state, DC_HOME);
    assert(!state.confirm_ms && state.params.frozen && state.view == DC_PEDAL_VIEW);
    press(&state, DC_RIGHT);
    for (unsigned i = 0; i < DC_CONFIRM_MS; i++) dc_tick(&state, 0, 0);
    assert(!state.confirm_ms && state.params.frozen && state.loop_layered);
    press(&state, DC_RIGHT);
    press(&state, DC_LEFT);
    assert(!state.confirm_ms && !state.params.frozen && !state.loop_layered && !state.params.wet_off);
}


static void test_stereo_dips(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    state.view = DC_DIPS_VIEW;
    assert(!state.latch && !state.params.miso && !state.params.spread);
    assert(dc_tick(&state, 0, 1) && state.dip_row == DC_DIP_MISO);
    press(&state, DC_PUSH);
    assert(state.params.miso && !state.params.spread && !state.latch);
    assert(dc_tick(&state, 0, INT32_MAX) && state.dip_row == DC_DIP_SPREAD);
    press(&state, DC_PUSH);
    assert(state.params.miso && state.params.spread && !state.latch);
    ds_view snapshot = {0};
    pv_draw_panel(guarded + 1, &snapshot, &state, 0);
    assert(guarded[1 + 85 * 240 + 8] != guarded[1 + 25 * 240 + 8]);
    press(&state, DC_PUSH);
    assert(state.params.miso && !state.params.spread);
    assert(dc_tick(&state, 0, INT32_MIN) && state.dip_row == DC_DIP_LATCH);
}

static void test_direct_panel(void)
{
    dc_state state;
    dc_init(&state, engine.params);
    press(&state, DC_HOME);
    press(&state, DC_FX);
    const uint8_t knobs[] = {DR_DELAY, DR_REVERB, DR_MIX, DR_CLOCK, DR_SIZE, DR_SPRAY};
    for (unsigned i = 0; i < sizeof knobs; i++) {
        assert(state.selected == knobs[i] && !state.panel_switch);
        press(&state, DC_PUSH);
    }
    assert(state.panel_switch == DC_PANEL_WET);
    press(&state, DC_REV);
    assert(state.selected == DR_CLOCK && !state.panel_switch);
    for (uint32_t i = 0; i < 2u * DC_PANEL_HOLD; i++) dc_tick(&state, 1u << DC_PUSH, 1);
    assert(state.selected == DR_MIX);
    for (uint32_t i = 0; i < 11u; i++) dc_tick(&state, 0, 0);
    assert(state.selected == DR_MIX && !state.panel_switch);
    assert(state.params.clock_milli == engine.params.clock_milli);
    press(&state, DC_FX);
    for (uint32_t i = 0; i < DC_PANEL_HOLD + 20u; i++) dc_tick(&state, 1u << DC_PUSH, 0);
    for (uint32_t i = 0; i < 11u; i++) dc_tick(&state, 0, 0);
    assert(state.panel_switch == DC_PANEL_LOOP);
    state.params.loop_mode = DR_LOOP_TAPE;
    state.params.shared_clock = 1;
    press(&state, DC_RIGHT);
    dc_tick(&state, 0, -1);
    assert(state.params.loop_mode == DR_LOOP_STRETCH && state.params.frozen);
    press(&state, DC_FX);
    assert(state.selected == DR_DELAY && !state.panel_switch);
    state.params.wet_mode = DR_WET_SLIP;
    dc_tick(&state, 0, 1);
    assert(state.params.slip_ms == engine.params.slip_ms + 10);
    press(&state, DC_CAB);
    press(&state, DC_PUSH);
    assert(state.panel_switch == DC_PANEL_WET);
    dc_tick(&state, 0, -2);
    assert(state.params.wet_mode == DR_WET_REVERB);
    press(&state, DC_PUSH);
    assert(state.panel_switch == DC_PANEL_ROUTE);
    dc_tick(&state, 0, 1);
    ds_view route_view = {.params = state.params};
    pv_draw_panel(guarded + 1, &route_view, &state, 0);
    assert(guarded[1 + 146 * 240 + 95] == 0x0aff);  /* Focus fills the card. */
    assert(guarded[1 + 148 * 240 + 120] == 0x8318); /* Active middle detent. */
    assert(guarded[1 + 146 * 240 + 22] == 0x0501);
    assert(guarded[1 + 146 * 240 + 168] == 0x0501);
    dc_tick(&state, 0, 2);
    assert(state.params.routing == DR_ROUTE_LOOP);
    press(&state, DC_PUSH);
    assert(state.panel_switch == DC_PANEL_LOOP);
    dc_tick(&state, 0, -1);
    assert(state.params.loop_mode == DR_LOOP_ENV && state.params.frozen);
    press(&state, DC_PUSH);
    assert(!state.panel_switch && state.selected == DR_DELAY);
    press(&state, DC_CAB);
    press(&state, DC_PUSH);
    press(&state, DC_HOME);
    assert(state.view == DC_SWITCHES_VIEW && !state.panel_switch);
}

int main(void)
{
    dr_init(&engine);
    test_overdub_gesture();
    test_wet_freeze_gestures();
    test_stretch_latch();
    test_overdub_dead_zone();
    test_latch_survives_env();
    test_layered_release();
    test_stereo_dips();
    dc_state state;
    dc_init(&state, engine.params);
    press(&state, DC_RIGHT);
    assert(state.params.frozen && !state.params.bypass);
    press(&state, DC_LEFT);
    assert(state.params.frozen && state.params.wet_off && !state.params.bypass);
    press(&state, DC_HOME);
    assert(state.view == DC_PEDAL_VIEW);
    press(&state, DC_LEFT);
    assert(!state.params.wet_off && !state.params.bypass);
    press(&state, DC_HOME);
    assert(state.view == DC_SWITCHES_VIEW);
    press(&state, DC_HOME);
    assert(state.view == DC_DIPS_VIEW);
    press(&state, DC_HOME);
    assert(state.view == DC_ADVANCED_VIEW);
    press(&state, DC_DLY); assert(state.selected == DR_DELAY);
    press(&state, DC_REV); assert(state.selected == DR_REVERB);
    press(&state, DC_FX); assert(state.selected == DR_SIZE);
    dc_tick(&state, 0, 99999); assert(state.params.size_ms == 350);
    dc_tick(&state, 0, -99999); assert(state.params.size_ms == 30);
    for (uint32_t k = 0; k < DR_PARAMETERS; k++) press(&state, DC_PUSH);
    assert(state.selected == DR_SIZE);
    char text[24];
    dc_value(text, &state.params, DR_SIZE); assert(!strcmp(text, "30 MS"));
    dc_value(text, &state.params, DR_RATE_PARAM); assert(!strcmp(text, "100%"));
    /* A bouncing footswitch must not produce a freeze toggle. */
    for (uint32_t i = 0; i < 20; i++) dc_tick(&state, (uint16_t)((i % 2u) << DC_RIGHT), 0);
    assert(state.params.frozen);
    ds_view view = {0};
    guarded[0] = guarded[240u * 240u + 1u] = 0xface;
    test_battery();
    for (uint32_t i = 0; i < DR_CAPACITY; i++) dr_process(&engine, (int16_t)(i * 19u));
    ds_snapshot(&view, &engine);
    for (uint32_t k = 0; k < DR_PARAMETERS; k++) {
        ds_draw(guarded + 1, &view, k, 0);
        assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
    }
    view.fault = 7; view.input_peak = 0x7fffff;
    ds_draw(guarded + 1, &view, DR_CLOCK, 1);
    assert(guarded[0] == 0xface && guarded[240u * 240u + 1u] == 0xface);
    test_menu();
    test_dial_positions();
    test_simultaneous_stomps();
    test_direct_panel();
    test_wet_mode();
    dc_init(&state, engine.params);
    press(&state, DC_HOME);
    press(&state, DC_HOME);
    press(&state, DC_PUSH);
    assert(dc_tick(&state, 0, 3) && state.wet_choice == DR_WET_SLIP);
    assert(state.params.wet_mode == DR_WET_BASELINE);
    press(&state, DC_PUSH);
    assert(state.params.wet_mode == DR_WET_SLIP);
    press(&state, DC_HOME);
    press(&state, DC_HOME);
    press(&state, DC_HOME);
    press(&state, DC_FX);
    assert(dc_parameter(&state.params, state.selected) == DR_SLIP_TIME);
    dc_tick(&state, 0, 2);
    assert(state.params.slip_ms == 100);
    press(&state, DC_DLY);
    assert(dc_parameter(&state.params, state.selected) == DR_SLIP_PITCH);
    dc_tick(&state, 0, -8);
    dc_value(text, &state.params, DR_SLIP_PITCH);
    assert(!strcmp(text, "0 ST REV") && state.params.delay_ms == engine.params.delay_ms);
    press(&state, DC_HOME);
    assert(dc_tick(&state, 0, DC_LOOP_ROW) && state.switch_row == DC_LOOP_ROW);
    press(&state, DC_PUSH);
    assert(state.loop_picker && dc_tick(&state, 0, 1) && state.loop_choice == DR_LOOP_TAPE);
    assert(state.params.loop_mode == DR_LOOP_GRAINS);
    press(&state, DC_PUSH);
    assert(!state.loop_picker && state.params.loop_mode == DR_LOOP_TAPE);
    press(&state, DC_RIGHT);
    press(&state, DC_PUSH);
    assert(!state.loop_picker);
    press(&state, DC_HOME);
    press(&state, DC_HOME);
    press(&state, DC_HOME);
    press(&state, DC_REV);
    dc_tick(&state, 0, -99);
    dc_value(text, &state.params, DR_CLOCK);
    assert(!strcmp(text, "2K CLK"));
    dc_tape_window(text, DR_CAPACITY, state.params.tape_clock);
    assert(!strcmp(text, "32.77S"));
    dc_tape_ratio(text, 8, 10);
    assert(!strcmp(text, "50% CLK"));
    press(&state, DC_MOD);
    dc_tick(&state, 0, -10);
    assert(state.params.tape_length == 50 && state.params.size_ms == engine.params.size_ms);
    press(&state, DC_CAB);
    dc_tick(&state, 0, -3);
    dc_value(text, &state.params, dc_parameter(&state.params, state.selected));
    assert(!strcmp(text, "1X REV"));
    press(&state, DC_RIGHT);
    press(&state, DC_HOME);
    state.params.shared_clock = 1;
    assert(dc_tick(&state, 0, DC_ROUTE_ROW - DC_LOOP_ROW));
    press(&state, DC_PUSH);
    assert(state.route_picker && state.route_choice == DR_ROUTE_INPUT);
    assert(dc_tick(&state, 0, 2) && state.route_choice == DR_ROUTE_LOOP);
    press(&state, DC_HOME);
    assert(!state.route_picker && state.params.routing == DR_ROUTE_INPUT);
    press(&state, DC_PUSH);
    assert(dc_tick(&state, 0, 2));
    press(&state, DC_PUSH);
    assert(!state.route_picker && state.params.routing == DR_ROUTE_LOOP);
    dc_value(text, &state.params, DR_CLOCK);
    assert(!strcmp(text, "2K CLK"));
    dc_value(text, &state.params, DR_DELAY_TIME);
    assert(!strcmp(text, "2880 MS"));
    puts("Controls/UI: debounce, mapping, wet mode, footswitches, pixel guards PASS");
    return 0;
}
