// T1 warm handoff only. The caller supplies a stack and independent reset deadline.
#include "tusb.h"
#include "device/dcd.h"
#include "dwc2_common.h"
#include "pads.h"
#include "enum_eq.h"
#include "io.h"
#ifdef KOZA_USB_CAPTURE
#include "capture.h"
#endif
#ifdef KOZA_USB_BRIDGE
#include "bridge.h"
#endif

static uint32_t start_ticks;
static bool polling;

static uint32_t timer_ticks(void) {
    return *(volatile const uint32_t *)0x40004004u;
}

uint32_t tusb_time_millis_api(void) {
    return (start_ticks - timer_ticks()) / 16u;
}

void dwc2_dcd_int_enable(uint8_t rhport) {
    polling = rhport == 0;
}

void dwc2_dcd_int_disable(uint8_t rhport) {
    (void)rhport;
    polling = false;
}

bool dcd_init(uint8_t rhport, const tusb_rhport_init_t *init) {
    dwc2_regs_t *regs = DWC2_REG(0);
    if (rhport || init->speed != TUSB_SPEED_FULL || regs->gsnpsid != 0x5532400au ||
        regs->ghwcfg1 != 0 || regs->ghwcfg2 != 0x238ed950u || regs->ghwcfg3 != 0x03c8f4e8u ||
        regs->ghwcfg4 != 0xd7f08020u || regs->gahbcfg != 0x2fu || regs->gusbcfg != 0x40001440u ||
        regs->grxfsiz != 61 || regs->gnptxfsiz != 0x0021003du || regs->gdfifocfg != 0x03c80400u ||
        (regs->dcfg & 3u) != 3u || ((regs->dsts >> 1) & 3u) != 3u) {
        return false;
    }

    regs->gahbcfg &= ~GAHBCFG_GINT;
    dcd_disconnect(0);
    uint32_t detached = timer_ticks();
    while (detached - timer_ticks() < 4000u) {
    }
    regs->daintmsk = 0;
    regs->gintmsk = GINTMSK_USBRST | GINTMSK_ENUMDNEM;
    regs->gintsts = UINT32_MAX;
    dcd_connect(0);
    return true;
}

void koza_usb_main(void);
__attribute__((section(".entry"))) void koza_usb_main(void) {
    start_ticks = timer_ticks();
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
#ifndef KOZA_USB_TONE
    const struct t1_ports ports = {(volatile uint32_t *)0x40001000u,
                                   (volatile uint32_t *)0x4000d000u};
    if (!t1_begin(ports))
        return;
#endif
    if (!tud_rhport_init(0, &init)) {
#ifndef KOZA_USB_TONE
        (void)t1_restore(ports);
#endif
        return;
    }
    while (tusb_time_millis_api() < 5500u) {
#if defined(KOZA_USB_EQ)
        // Audio builds skip t1_begin. The loader pad state already reads the
        // physical KEY on T1: a duplex EQ run decoded taps, a double tap and a hold.
        bridge_key(board_pressed(), tusb_time_millis_api());
#elif defined(KOZA_USB_GESTURE_SELFTEST)
        uint32_t ms = tusb_time_millis_api();
        // Test image only. Simulate a tap, double and hold without driving the EQ pin.
        bool down = (ms >= 1200 && ms < 1300) || (ms >= 1900 && ms < 2000) ||
                    (ms >= 2150 && ms < 2250) || (ms >= 2700 && ms < 3600);
        eq_sample(down, ms);
#elif !defined(KOZA_USB_TONE)
        eq_sample(board_pressed(), tusb_time_millis_api());
#endif
        if (polling) {
            dcd_int_handler(0);
        }
        tud_task_ext(0, false);
#ifdef KOZA_USB_CAPTURE
        capture_poll();
#endif
#ifdef KOZA_USB_BRIDGE
        bridge_poll();
#endif
    }
#ifdef KOZA_USB_BRIDGE
    bridge_cancel();
#endif
    dcd_disconnect(0);
#ifndef KOZA_USB_TONE
    (void)t1_restore(ports);
#endif
}
