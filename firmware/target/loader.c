/* SPDX-License-Identifier: GPL-3.0-only */
/* Derived from Felucca loader.c, Copyright (C) 2026 Leo Kuroshita,
 * Hugelton Instruments. The portable checked loader core is imported unchanged. */
#include <stdint.h>
#define FELUCCA_LOADER 1
#define FELUCCA_CDC 0
#define FELUCCA_UAC 0
#define FELUCCA_OTA 1
#define FELUCCA_OTA_DRYRUN 0
#define FELUCCA_USB_PID 0x0002
#define FELUCCA_USB_MANUFACTURER "Disposition"
#define FELUCCA_USB_PRODUCT "Disposition Update"
#define FELUCCA_ID "ota-BlackBox_960"
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#include "fm1_time.h"
#include "fm1_sys.h"
#define FL_RANGE_OK(off, n) (FL_IN(off, n, BB_APP_LO, BB_APP_HI) || FL_IN(off, n, 0xe0000u, 0xe5000u))
#include "fm1_flash.h"
#include "flash_policy.h"
static int ldr_flash_supported(void) { return bb_flash_supported(fl_jedec_ram()); }
#include "../../vendor/platform/firmware/bsp/chip/libc.c"
#include "../../vendor/platform/firmware/bsp/chip/usb.c"

static uint32_t loader_ms(void)
{
    static uint32_t last, remainder, ms;
    uint32_t now = fm1_ticks();
    remainder += now - last; last = now;
    ms += remainder / 24000u; remainder %= 24000u;
    return ms;
}
static void loader_poll(void)
{
    static uint32_t last;
    uint32_t now = fm1_ticks();
    fm1_wdt_feed();
    if (now - last >= 500u * FM1_TICKS_PER_US) { last = now; usb_poll(); }
}
static uint32_t ota_now_ms(void) { return loader_ms(); }
static void ota_idle(void) { loader_poll(); }
static int ota_erase(uint32_t off) { (void)off; return -1; }
static int ota_prog(uint32_t off, const void *p, uint32_t n) { (void)off; (void)p; (void)n; return -1; }
static int ota_fread(uint32_t off, void *p, uint32_t n) { return fl_read_ram(off, p, n); }
static void ota_show(uint32_t step, int32_t code) { (void)step; (void)code; }
static void ota_commit(const uint8_t *parm) { (void)parm; }
#include "../../vendor/platform/firmware/bsp/chip/ota.c"
static int ldr_fread(uint32_t off, void *p, uint32_t n) { return fl_read_ram(off, p, n); }
static int ldr_erase(uint32_t off) { uint32_t took; return fl_erase4k_ram(off, &took); }
static int ldr_prog(uint32_t off, const void *p, uint32_t n)
{ uint32_t took; return fl_prog_ram(off, p, n, &took); }
static void ldr_record_clear(void) { fm1_updata_parm_clear(); }
static void ldr_progress(uint32_t done, uint32_t total) { (void)done; (void)total; loader_poll(); }
#include "../../vendor/platform/firmware/loader/ldr_core.c"

extern uint32_t _bss_start[], _bss_end[];
void ldr_cstart(void)
{
    fm1_cpu1_stop();
    ldr_record_clear();
    for (uint32_t *p = _bss_start; p < _bss_end; p++) *p = 0;
    fm1_time_init(); fm1_wdt_arm(0x0d);
    usb_start();
    for (;;) {
        loader_poll(); usb_retry(loader_ms()); ota_service();
        if (usb.uboot_req) {
            usb_detach(); fm1_delay_ms(30); fm1_enter_uboot();
        }
        if (usb.ota_req) {
            usb.ota_req = 0;
            if (!ldr_session()) {
                fm1_delay_ms(200); usb_detach(); fm1_delay_ms(30); fm1_core_reset();
            }
        }
    }
}
