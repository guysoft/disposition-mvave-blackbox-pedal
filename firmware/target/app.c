/* SPDX-License-Identifier: GPL-3.0-only */
/* Standalone Disposition application; platform source is imported unchanged.
 * This application has not been hardware-tested. V17 only, no persistence/BLE. */
#include <stdint.h>
#include "build_identity.h"
#define FELUCCA_LOADER 1             /* Polled USB, not synth scheduling. */
#define FELUCCA_CDC 0
#define FELUCCA_UAC DP_GRANULAR
#define FELUCCA_UAC_48K 0
#define FELUCCA_UAC_OUT FELUCCA_UAC
#define FELUCCA_UAC_DEEP 1
#define FELUCCA_OTA 1
#define FELUCCA_OTA_DRYRUN 0
#define FELUCCA_OTA_RAMONLY 1
#define FELUCCA_USB_PID 0x0001
#define FELUCCA_ID "BlackBox_960"
#define FM1_CPU1 0
#define FM1_CRASH_CTX_N 1
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#include "fm1_time.h"
#include "fm1_sys.h"
#include "fm1_irq.h"
#include "fm1_timer.h"
#define FL_RANGE_OK(off, n) FL_IN(off, n, 0xe0000u, 0xe5000u)
#include "fm1_flash.h"
#include "flash_policy.h"
#include "../../vendor/platform/firmware/bsp/chip/libc.c"
#define FELUCCA_USB_MANUFACTURER "Disposition"
#define FELUCCA_USB_PRODUCT "Disposition"
#include "../boards/blackbox/audio.h"
#define HALF_FRAMES DA_FRAMES
#define FELUCCA_UAC_RING_ATTR __attribute__((section(".pool")))
#include "../../vendor/platform/firmware/bsp/chip/usb.c"
#include "usb_audio.h"
#include "../dsp/realtime.c"
#include "../pedal/controls.c"
#include "../ui/screen.c"
#include "../ui/pedal_view.c"
#include "../boards/blackbox/battery.h"
extern void isr_timer5(void), isr_alnk0(void);
static const char dp_image_identity[] __attribute__((used)) =
    "Disposition/v17/" DP_MODE_TAG "/" DP_SOURCE_HEX;
#include "../boards/blackbox/panel.h"
#include "fm1_lcd_hw.h"
static void bb_capture_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{ (void)x; (void)y; (void)w; (void)h; (void)c; }
static void bb_capture_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *p)
{ (void)x; (void)y; (void)w; (void)h; (void)p; }
#include "../../vendor/platform/firmware/src/lcd.c"

static dr_engine engine __attribute__((section(".pool")));
static uint16_t framebuffer[240u * 240u] __attribute__((section(".pool")));
static int32_t tx[2u * DA_WORDS] __attribute__((aligned(4)));
static volatile int32_t rx[2u * DA_WORDS] __attribute__((aligned(4)));
#if FELUCCA_UAC_OUT
static int32_t usb_input[DA_WORDS];
#endif
static ds_view views[2], screen_view;
static volatile uint32_t published, audio_on, audio_fault, audio_blocks, audio_late, audio_max;
static volatile uint32_t screen_frozen;
static uint32_t screen_lease_ms;
static uint32_t audio_half, audio_pending, input_peak, output_peak;
static uint32_t previous_tick;
static dr_audio audio_path;
typedef struct { dr_params params; uint32_t gain; } da_command;
static da_command commands[2];
static volatile uint32_t command_slot;
static dc_state panel;
static bb_input_t encoder;
static volatile int32_t encoder_total;
static uint32_t encoder_taken, flash_supported;
#if FELUCCA_UAC
static volatile uint32_t usb_timer_owned;
#endif
static struct { uint32_t magic, build, boots, fatal; } retained __attribute__((section(".noinit")));

static uint32_t dp_now_ms(void)
{
    static uint32_t last, remainder, ms;
    uint32_t now = fm1_ticks();
    remainder += now - last; last = now;
    ms += remainder / 24000u; remainder %= 24000u;
    return ms;
}

static void dp_usb_poll(void)
{
    static uint32_t last, fed;
    uint32_t now = fm1_ticks();
    if (now - fed >= 5000u * FM1_TICKS_PER_US) { fed = now; fm1_wdt_feed(); }
#if FELUCCA_UAC
    if (usb_timer_owned) return;
#endif
    if (now - last >= 500u * FM1_TICKS_PER_US) { last = now; usb_poll(); }
}

static void dp_stop_audio(uint32_t fault)
{
    da_stop();
    fm1_irq_mask(FM1_IRQ_ALNK0);
    audio_on = 0;
#if FELUCCA_UAC
    uac.go = 0; /* Do not repeat the last sample with the renderer stopped. */
#endif
    if (fault) audio_fault = fault;
}

static void fm1_fault(const fm1_crash_t *crash)
{
    (void)crash;
    da_stop();
    retained.fatal = 1;
    fm1_reboot(); /* Next boot stays audio-muted, serving USB. No recovery writes. */
}

void fm1_timer5_irq(void)
{
    fm1_timer5_ack();
    int32_t step = bb_encoder(&encoder, (uint8_t)(FM1_PR(FM1_PC, FM1_IN) & 3u));
    /* Unsigned cumulative count wraps without overflowing signed C arithmetic. */
    encoder_total = (int32_t)((uint32_t)encoder_total + (uint32_t)step);
    static uint32_t sub;
#if FELUCCA_UAC
    if (usb_timer_owned && (sub == 4u || sub == 9u)) usb_poll();
#endif
    if (++sub == 10u) { sub = 0; fm1_ms++; }
}

static void dp_publish(void)
{
    uint32_t next = published + 1u;
    ds_view *v = &views[next & 1u];
    ds_snapshot(v, &engine);
    v->blocks = audio_blocks; v->max_us = audio_max; v->late = audio_late;
    v->fault = audio_fault; v->input_peak = input_peak; v->output_peak = output_peak;
    v->lcd_timeouts = fm1_lcd_timeouts;
    input_peak = output_peak = 0;
    RING_PUBLISH();
    published = next;
}

void fm1_alnk0_irq(void)
{
    uint32_t now = fm1_ticks();
    uint32_t pending = DA8(8) & 0x30u;
    if (!pending || !audio_on) return;
    DA8(8) = (uint8_t)(pending >> 4); /* Ack before work; retain the other channel. */
    if (audio_pending & pending) { audio_late++; dp_stop_audio(2); return; }
    audio_pending |= pending;
    if (audio_pending != 0x30u) return;
    audio_pending = 0;
    if (previous_tick && now - previous_tick > DA_FRAMES * 544u * 3u / 2u) {
        audio_late++; dp_stop_audio(3); return;
    }
    previous_tick = now;
    uint32_t base = audio_half * DA_WORDS;
    /* ADC top byte is zero. A surviving sentinel means this half was not
     * completed: stop instead of guessing/resynchronizing the DMA phase. */
    if ((uint32_t)rx[base + DA_WORDS - 1u] == DA_SENTINEL) {
        dp_stop_audio(4); return;
    }
    da_command control = commands[command_slot];
    dr_configure(&engine, control.params);
#if FELUCCA_UAC
    uac_render_start();
#endif
#if FELUCCA_UAC_OUT
    int usb_playing = usb.up && usb.config && !usb.suspended && uo.alt;
    if (usb_playing) {
        /* The platform resampler adds into a buffer. Give it silence and
         * use the result before DSP, not as a post-effect monitor mix. */
        for (uint32_t i = 0; i < DA_WORDS; i++) usb_input[i] = 0;
        uac_play(usb_input, DA_FRAMES, 4096u);
    } else {
        uo.go = 0;
        uo_r = uo_w;
    }
#endif
    for (uint32_t frame = 0; frame < DA_FRAMES; frame++) {
        int32_t raw = dr_rj24((uint32_t)rx[base + frame * 2u]);
#if FELUCCA_UAC_OUT
        if (usb_playing)
            raw = dp_usb_input(raw, usb_input[frame * 2u], usb_input[frame * 2u + 1u]);
#endif
        uint32_t magnitude = (uint32_t)(raw < 0 ? -raw : raw);
        if (magnitude > input_peak) input_peak = magnitude;
        dr_frame output = dr_audio_frame(&audio_path, &engine, raw, control.gain, DP_GRANULAR);
        tx[base + frame * 2u] = output.left;
        tx[base + frame * 2u + 1u] = output.right;
        magnitude = (uint32_t)(output.left < 0 ? -output.left : output.left);
        if (magnitude > output_peak) output_peak = magnitude;
        magnitude = (uint32_t)(output.right < 0 ? -output.right : output.right);
        if (magnitude > output_peak) output_peak = magnitude;
    }
    rx[base + DA_WORDS - 1u] = (int32_t)DA_SENTINEL;
    audio_half ^= 1u;
    audio_blocks++;
    if (!(audio_blocks & 15u)) dp_publish();
#if FELUCCA_UAC
    uac_tap(tx + base, DA_FRAMES);
#endif
    uint32_t elapsed = fm1_ticks() - now;
    uint32_t us = elapsed / FM1_TICKS_PER_US;
    if (us > audio_max) audio_max = us;
    if (elapsed >= DA_FRAMES * 544u || (DA8(8) & 0x30u)) {
        audio_late++; dp_stop_audio(5);
    }
}

static uint32_t ota_now_ms(void) { return dp_now_ms(); }
static void ota_idle(void) { dp_usb_poll(); }
static int ota_erase(uint32_t off)
{
    uint32_t took;
    if (!flash_supported || !FL_IN(off, 4096u, 0xe0000u, 0xe5000u)) return -8;
    return fl_erase4k(off, &took);
}
static int ota_prog(uint32_t off, const void *p, uint32_t n)
{
    if (!flash_supported || !FL_IN(off, n, 0xe0000u, 0xe5000u)) return -8;
    return fl_write(off, p, n);
}
static int ota_fread(uint32_t off, void *p, uint32_t n)
{
    if (!flash_supported || !FL_IN(off, n, 0xe0000u, 0xe5000u)) return -8;
    fm1_irq_off();
    int result = FL_FAR(fl_read_ram)(off, p, n);
    fm1_irq_on();
    return result;
}
static void ota_show(uint32_t step, int32_t code) { (void)step; (void)code; }
static void ota_commit(const uint8_t *parm)
{
    usb_detach(); fm1_delay_ms(30); fm1_enter_update(parm);
}
#include "../../vendor/platform/firmware/bsp/chip/ota.c"

/* Read-only diagnostics in M-UPGRADE framing: no parameter or storage writes.
 * 0x60: eight little-endian u32 fields; 0x62: 32 raw source-SHA256 bytes;
 * 0x64: peaks, capture state and memory statistics.
 * 0x68 SCREEN: op 0 freeze, 1 read 16 pixels at index, 2 release. Freezing stops
 * redrawing so a multi-reply read is one consistent frame; it expires by itself.
 * Replies: 0x68 with 4 geometry bytes (freeze/release) or 32 pixel bytes (read),
 * 0x69 with a reason byte when the read is refused. Nothing is written. */
#define DP_SCREEN_CHUNK 16u
#define DP_SCREEN_PIXELS (240u * 240u)
#define DP_SCREEN_LEASE_MS 10000u

static void dp_screen_command(uint32_t n)
{
    const uint8_t *a = ota_dec + 6;
    uint8_t body[32] = {0};
    uint32_t op = n ? a[0] : 0xFFu;
    if (op == 0u && n == 1u) {
        screen_frozen = 1;
        screen_lease_ms = dp_now_ms();
        body[0] = 1u; body[1] = 240u; body[2] = 240u; body[3] = DP_SCREEN_CHUNK;
        ota_send_msg(0x68, body, 4);
    } else if (op == 2u && n == 1u) {
        screen_frozen = 0;
        body[0] = 0u; body[1] = 240u; body[2] = 240u; body[3] = DP_SCREEN_CHUNK;
        ota_send_msg(0x68, body, 4);
    } else if (op == 1u && n == 3u) {
        uint32_t index = (uint32_t)a[1] | (uint32_t)a[2] << 8;
        if (!screen_frozen || (index % DP_SCREEN_CHUNK) ||
            index + DP_SCREEN_CHUNK > DP_SCREEN_PIXELS) {
            body[0] = 2u;                            /* not frozen, or outside the frame */
            ota_send_msg(0x69, body, 1);
            return;
        }
        screen_lease_ms = dp_now_ms();               /* streaming renews the lease */
        for (uint32_t i = 0; i < DP_SCREEN_CHUNK; i++) {
            uint16_t wire = framebuffer[index + i];
            uint16_t color = (uint16_t)((wire << 8) | (wire >> 8)); /* wire order -> RGB565 */
            body[i * 2u] = (uint8_t)color;
            body[i * 2u + 1u] = (uint8_t)(color >> 8);
        }
        ota_send_msg(0x68, body, DP_SCREEN_CHUNK * 2u);
    } else {
        body[0] = 3u;                                /* unknown op/argument shape */
        ota_send_msg(0x69, body, 1);
    }
}

static void dp_diagnostics(uint32_t decoded)
{
    if (decoded < 7u) return;
    if (ota_dec[2] == 0x68u) {
        dp_screen_command(decoded - 7u);
        return;
    }
    if (decoded != 7u) return;
    uint8_t body[32];
    if (ota_dec[2] == 0x60u) {
        uint32_t words[8] = {1u | ((uint32_t)DP_GRANULAR << 16), audio_fault,
            audio_blocks, audio_late, audio_max, fm1_lcd_timeouts, retained.boots, flash_supported};
        for (uint32_t i = 0; i < 8; i++) ota_wr32(body + i * 4u, words[i]);
        ota_send_msg(0x60, body, 32);
    } else if (ota_dec[2] == 0x62u) {
        static const uint8_t source[32] = DP_SOURCE_BYTES;
        ota_send_msg(0x62, source, 32);
    } else if (ota_dec[2] == 0x64u) {
        const ds_view *v = &views[published & 1u];
        uint32_t words[8] = {v->input_peak, v->output_peak, v->valid, v->rejected,
            v->write, panel.selected, commands[command_slot].gain,
            v->params.frozen | (v->params.bypass << 1)};
        for (uint32_t i = 0; i < 8; i++) ota_wr32(body + i * 4u, words[i]);
        ota_send_msg(0x64, body, 32);
    } else if (ota_dec[2] == 0x66u) {
        uint32_t words[8] = {panel.stable, panel.candidate, panel.view, panel.selected,
                             ~FM1_PR(FM1_PA, FM1_IN), ~FM1_PR(FM1_PH, FM1_IN),
                             encoder.enc_prev, 0x666u};
        for (uint32_t i = 0; i < 8; i++) ota_wr32(body + i * 4u, words[i]);
        ota_send_msg(0x66, body, 32);
    }
}

static void dp_read_snapshot(void)
{
    uint32_t before;
    do {
        before = published;
        RING_PUBLISH();
        screen_view = views[before & 1u];
        RING_PUBLISH();
    } while (before != published);
    screen_view.fault = audio_fault;
    screen_view.late = audio_late;
    screen_view.lcd_timeouts = fm1_lcd_timeouts;
    uint8_t overdub = screen_view.params.overdub;
    screen_view.params = panel.params;
    screen_view.params.overdub &= overdub;
}

static void dp_main(void)
{
    fm1_wdt_arm(0x0d);
    db_panel_init();
    dr_init(&engine);
    dr_params startup = engine.params;
    startup.shared_clock = DP_GRANULAR;
    if (DP_GRANULAR) {
        startup.wet_mode = DR_WET_REVERB;
        startup.loop_mode = DR_LOOP_TAPE;
    }
    dr_configure(&engine, startup);
    dc_init(&panel, engine.params);
    panel.passthrough = !DP_GRANULAR;
    if (DP_GRANULAR) {
        panel.view = DC_PEDAL_VIEW;
        panel.selected = DR_DELAY;
    }
    commands[0] = commands[1] = (da_command){.params = engine.params};
    usb_start(); /* USB before display and codec. */
    lcd_init();
    lcd_sync();
    if (DP_GRANULAR) db_led_init();
    flash_supported = bb_flash_supported(FL_FAR(fl_jedec_ram)());
    int32_t master = fm1_adc_read(FM1_ADC_MASTER);
    if (master >= 0) commands[0].gain = commands[1].gain = dr_master_gain((uint32_t)master);
    encoder.enc_prev = (uint8_t)(FM1_PR(FM1_PC, FM1_IN) & 3u);
#if FELUCCA_UAC
    usb_timer_owned = 1;
#endif
    fm1_timer5_start(isr_timer5, 4);
    rx[DA_WORDS - 1u] = rx[2u * DA_WORDS - 1u] = (int32_t)DA_SENTINEL;
    if (!retained.fatal) {
        audio_on = 1;
        da_start(tx, (int32_t *)(uintptr_t)rx, isr_alnk0);
    } else {
        audio_fault = 1;
        fm1_irq_enable_all();
    }
    uint32_t last_keys = 0, last_adc = 0, last_frame = 0, row = 240, dma_started = 0;
    int display_failed = 0;
    uint16_t ladder = 0;
    uint32_t gain = commands[0].gain;
    uint32_t seen_loop_cycles = 0, loop_pulse_start = 0u - 310u;
    uint8_t loop_pulse = 0;
    uint8_t led_mask = 0;
    uint32_t last_battery = 0u - 1000u, battery_filtered = 0;
    uint8_t battery = 0;
    for (;;) {
        uint32_t ms = dp_now_ms();
        if (screen_frozen && ms - screen_lease_ms > DP_SCREEN_LEASE_MS) screen_frozen = 0;
        dp_usb_poll(); usb_retry(ms);
        mi_r = mi_w; /* Notes are not pedal parameter commands. */
        dp_diagnostics(ota_service());
        if (usb.uboot_req) {
            fm1_irq_mask(FM1_IRQ_TIMER5);
            dp_stop_audio(0); lcd_sync(); usb_detach(); fm1_delay_ms(30); fm1_enter_uboot();
        }
        if (usb.ota_req) {
            usb.ota_req = 0;
            fm1_irq_mask(FM1_IRQ_TIMER5);
            dp_stop_audio(6);
#if FELUCCA_UAC
            uac_stream(0);
#if FELUCCA_UAC_OUT
            uo_stream(0);
#endif
            usb_timer_owned = 0; /* OTA service polls only from main. */
#endif
            lcd_sync();
            if (flash_supported) ota_session();
            /* On a refused/failed update stay USB-responsive and audio-muted.
             * No automatic retry, restart, stock restore or factory write. */
        }
        if (ms - last_adc >= 20u) {
            last_adc = ms;
            int32_t value = fm1_adc_read(BB_ADC_KEYS);
            if (value >= 0) ladder = bb_ladder(value);
            value = fm1_adc_read(FM1_ADC_MASTER);
            gain = value < 0 ? 0u : dr_master_gain((uint32_t)value);
            if (ms - last_battery >= 1000u) {
                last_battery = ms;
                battery = (uint8_t)db_battery_percent(&battery_filtered, fm1_adc_read(FM1_ADC_BATT));
                if (!battery) battery_filtered = 0;
            }
        }
        if (ms != last_keys) {
            last_keys = ms;
            uint32_t total = (uint32_t)encoder_total;
            int32_t steps = (int32_t)(total - encoder_taken);
            encoder_taken = total;
            dc_tick(&panel, db_keys(ladder), steps);
            uint32_t next = command_slot ^ 1u;
            commands[next] = (da_command){.params = panel.params, .gain = gain};
            RING_PUBLISH(); command_slot = next;
        }
        if (DP_GRANULAR) {
            const ds_view *status = &views[published & 1u];
            uint32_t cycles = status->loop_cycles;
            /* Give the LCD a frame to show each phase of the pulse. */
            if (cycles != seen_loop_cycles && ms - loop_pulse_start >= 310u) {
                seen_loop_cycles = cycles;
                loop_pulse_start = ms;
            }
            loop_pulse = ms - loop_pulse_start < 180u;
            unsigned leds = ds_status_leds(&status->params, audio_on && !audio_fault, loop_pulse);
            uint8_t mask = (leds & DS_LED_WET ? DB_LED_FX : 0u) |
                           (leds & DS_LED_LOOP ? DB_LED_CAB : 0u);
            if (mask != led_mask) {
                db_led_write(mask);
                led_mask = mask;
            }
        }
        /* Full frame ~77 ms at 12 MHz, in four-row DMA strips. Never modify the
         * framebuffer while its transfer is active; USB/audio run between strips. */
        if (display_failed) continue;
        if (lcd_busy && !(BB_SPI(0) & 0x8000u)) {
            if (ms - dma_started > 20u) {
                fm1_lcd_timeouts++;
                dp_stop_audio(7);
                display_failed = 1; /* no blind SPI reset/retry */
            }
            continue;
        }
        lcd_sync();
        if (row < 240u) {
            lcd_blit(0, row, 240, 4, framebuffer + row * 240u);
            dma_started = ms;
            row += 4;
        } else if (!screen_frozen && ms - last_frame >= 120u) {
            last_frame = ms;
            dp_read_snapshot();
            screen_view.loop_pulse = loop_pulse;
            screen_view.battery = battery;
            screen_view.battery_usb = usb.config && !usb.suspended;
            pv_draw_panel(framebuffer, &screen_view, &panel, !DP_GRANULAR);
            row = 0;
        }
    }
}

extern uint32_t _bss_start[], _bss_end[], _pool_start[], _pool_end[];
extern uint32_t _data_start[], _data_end[], _data_load[], _rt_start[], _rt_end[], _rt_load[];

void fm1_cstart(void)
{
    fm1_cpu1_stop();
    fm1_time_init();
    for (uint32_t *p = _bss_start; p < _bss_end; p++) *p = 0;
    for (uint32_t *p = _pool_start; p < _pool_end; p++) *p = 0;
    uint32_t *source = _data_load;
    for (uint32_t *p = _data_start; p < _data_end; p++) *p = *source++;
    source = _rt_load;
    for (uint32_t *p = _rt_start; p < _rt_end; p++) *p = *source++;
    fm1_irq_init();
    fm1_mailbox_clear();
    if (retained.magic != 0x44535031u || retained.build != DP_BUILD_WORD) {
        retained.magic = 0x44535031u; retained.build = DP_BUILD_WORD;
        retained.boots = retained.fatal = 0;
    }
    retained.boots++;
    dp_main();
}
