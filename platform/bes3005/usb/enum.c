// T1 warm handoff only. The caller supplies a stack and independent reset deadline.
#include "tusb.h"
#include "device/dcd.h"
#include "dwc2_common.h"
#include "pads.h"
#include "enum_eq.h"
#include "io.h"
#include "port.h"
#ifdef KOZA_USB_CAPTURE
#include "capture.h"
#endif
#ifdef KOZA_USB_BRIDGE
#include "bridge.h"
#endif

void koza_usb_main(void);
__attribute__((section(".entry"))) void koza_usb_main(void) {
    port_begin();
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
        port_poll();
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
