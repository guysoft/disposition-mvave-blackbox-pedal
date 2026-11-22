/* SPDX-License-Identifier: GPL-3.0-only */
#include "../firmware/ui/pedal_view.h"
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
        uint32_t rows = page == DC_SWITCHES_VIEW ? DC_SWITCH_ROWS : DC_DIP_ROWS;
        uint8_t *cursor = page == DC_SWITCHES_VIEW ? &state.switch_row : &state.dip_row;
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
            /* Mint selection marker must move to the selected row/bank. */
            int x = page == DC_DIPS_VIEW && row >= DC_DIP_BANK_SIZE ? 124 : 8;
            uint32_t y = page == DC_SWITCHES_VIEW ? 25 + 30 * row :
                         45 + 15 * (row % DC_DIP_BANK_SIZE);
            assert(pixels[y * 240 + x] == 0xf69f);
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
    assert(state.view == DC_DIPS_VIEW && state.dip_row == 1);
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

int main(void)
{
    dr_init(&engine);
    dc_state state;
    dc_init(&state, engine.params);
    press(&state, DC_RIGHT);
    assert(state.params.frozen && !state.params.bypass);
    press(&state, DC_LEFT);
    assert(state.params.frozen && state.params.bypass);
    press(&state, DC_HOME);
    assert(state.view == DC_PEDAL_VIEW);
    press(&state, DC_LEFT);
    assert(!state.params.bypass);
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
    assert(dc_tick(&state, 0, DC_CLOCK_ROW - DC_LOOP_ROW));
    press(&state, DC_PUSH);
    assert(state.clock_picker && state.clock_choice == 1);
    dc_tick(&state, 0, -1);
    press(&state, DC_PUSH);
    assert(!state.clock_picker && state.params.shared_clock);
    dc_value(text, &state.params, DR_CLOCK);
    assert(!strcmp(text, "2K CLK"));
    dc_value(text, &state.params, DR_DELAY_TIME);
    assert(!strcmp(text, "2880 MS"));
    puts("Controls/UI: debounce, mapping, wet mode, footswitches, pixel guards PASS");
    return 0;
}
