// The entry of every koza-headset image, and the session from start to end.
//
// Who calls it: the image is linked to run at MEM_ENTRY, 0x20006400
// (headset.lds; the whole map is platform/bes3005/memory_map.h).
// koza_usb_main is the first byte of the
// image, in the .entry section. Two callers jump to it:
// - the bench loader (usbval), after loading a RAM image over USB; it sets
//   the stack below 0x2000a000 and its own reset deadline, longer than
//   KOZA_SESSION_MS plus the report time;
// - the flash switch in slot B (platform/bes3005/boot/switch.c), after
//   copying a KOZA_STANDALONE image out of flash; it also arms the watchdog
//   and sets the attempt bit (app/standalone.c).
// It returns to the bench caller when the session ends; the standalone build
// resets into the stock firmware instead.
//
// Order: pads and LED, the headset controls, USB, the analog front end, the
// codec engine; then the polling loop until the session ends; then teardown
// in reverse and a short reconnect so the host can read the final counters.
#include "standalone.h"
#include "../platform/bes3005/engine.h"
#include "../platform/bes3005/fpu.h"
#include "../platform/bes3005/memory_map.h"
#include "../platform/bes3005/usb/capture.h"
#include "../platform/bes3005/usb/headset.h"
#include "../platform/bes3005/usb/port.h"
#include "analog.h"
#include "io.h"
#include "pads.h"

#ifndef KOZA_SESSION_MS
#define KOZA_SESSION_MS 20000u
#endif
// A dry run sets KOZA_GATE_MS beyond the session so the output gate never opens.
#ifndef KOZA_GATE_MS
#define KOZA_GATE_MS 200u
#endif
enum { REPORT_MS = 2500, GATE_MS = KOZA_GATE_MS };

// The key GPIO and the pad mux, as the stock loader leaves them (docs/hardware.md).
static const struct t1_ports ports = {(volatile uint32_t *)0x40001000u,
                                      (volatile uint32_t *)0x4000d000u};

// The polling loop. audio: the engine runs; without it only USB is served,
// so the host can read the counters.
static void serve(uint32_t until_ms, bool audio) {
    const uint32_t began = port_ms(), gate_at = began + GATE_MS;
    bool open = false;
    while (port_ms() < until_ms && !headset_leaving()) {
        standalone_tick(began, audio);
        port_task();
        if (audio) {
            engine_poll();
            headset_inline_keys(); // before capture_poll, so that its mute covers the press
            capture_poll();
            if (engine_status()) {
                (void)t1_gate(false);
                return;
            }
            if (HEADSET_OUTPUT && !open && port_ms() >= gate_at && !(open = t1_gate(true)))
                return;
            headset_controls(port_ms() - began);
        }
        ++koza_report.loops;
    }
}

static void wait_ms(uint32_t ms) {
    const uint32_t end = port_ms() + ms;
    while (port_ms() < end) {
        standalone_tick(0, false);
    }
}

// USB, analog and engine up, the session, then off the bus. False if USB
// never started.
static bool run(void) {
    // USB first: dcd_init keeps the bus detached for 250 ms, longer than the
    // TX chain runs unattended. The host enumerates only after the engine runs.
    if (!port_start()) {
        koza_report.usb = 1;
        return false;
    }
    standalone_stage(3);
    // The speaker control's start value (unmuted, 0 dB), for hosts that never
    // set it, such as Android. Declared here: speaker.h needs TinyUSB.
    void speaker_apply(void);
    speaker_apply();
    const struct engine_config start = headset_engine_config();
    const bool analog = t1_analog_begin(HEADSET_OUTPUT);
    standalone_stage(analog ? 4 : 0x14);
    const bool audio = analog && engine_start(&start);
    standalone_stage(audio ? 5 : 0x15);
    // On a failed start, stay connected long enough for the host to read the
    // counters, which carry the fault codes.
    serve(audio ? KOZA_SESSION_MS : port_ms() + REPORT_MS, audio);
    // Leave the bus before the teardown so the host never sees a stalled device.
    port_connect(false);
    return true;
}

// Reconnect once more so the host can read the final counters.
static void report(void) {
    wait_ms(250);
    port_connect(true);
    serve(port_ms() + REPORT_MS, false);
    port_connect(false);
}

#ifdef KOZA_HEADSET_MEMTEST
// Diagnostic: is SRAM outside the image real, distinct memory? The SDK gives
// BEST3005 160 KB at 0x20000000. Below the bench's load address (leaving the
// first KB, where the SDK puts the ROM's vectors and reboot parameters) and
// above the RX slots, write each word's own address, then its inverse, and read both
// back; an alias of another bank fails the first pass. Returns the failing
// words, saturated at 0xffff, | the first failing address's 1 KB index << 16.
// The bench guard resets T1 after the session, so nothing here is restored.
static uint32_t memtest(void) {
    static const uint32_t ranges[][2] = {{MEM_SRAM + 0x400u, MEM_IMAGE - 0x100u},
                                         {MEM_RX_SLOTS, MEM_SRAM_END}};
    uint32_t fails = 0, first = 0;
    for (unsigned pass = 0; pass < 2; pass++) {
        for (unsigned r = 0; r < 2; r++)
            for (uint32_t a = ranges[r][0]; a < ranges[r][1]; a += 4)
                *(volatile uint32_t *)a = pass ? ~a : a;
        for (unsigned r = 0; r < 2; r++)
            for (uint32_t a = ranges[r][0]; a < ranges[r][1]; a += 4)
                if (*(volatile uint32_t *)a != (pass ? ~a : a)) {
                    if (!fails++)
                        first = (a - MEM_SRAM) >> 10;
                }
    }
    return (fails > 0xffffu ? 0xffffu : fails) | first << 16;
}
#endif

// The whole session. Out of line, so the start region holds only the entry.
__attribute__((noinline)) static void session(void) {
    const uint32_t cpacr = fpu_enable();
    standalone_begin();
    standalone_stage(1);
    port_begin();
    koza_report = (struct headset_report){.magic = HEADSET_MAGIC};
#ifdef KOZA_HEADSET_MEMTEST
    koza_report.variant = memtest();
#endif
    // The key needs its pull-up and the LEDs their outputs. Without the
    // loader's pad state, run without them.
    const bool pads = t1_begin(ports);
    standalone_stage(pads ? 2 : 0x12);
    headset_begin(pads);
    const bool usb = run();
    koza_report.ms = port_ms();
    engine_stats(&koza_report.stats);
    // Section 5b: the gate closes before the DMA chains run out.
    (void)t1_gate(false);
    engine_stop();
    t1_analog_end();
    koza_report.engine = engine_status();
    koza_report.analog = t1_analog_status();
    if (pads) {
        board_rgb(0);
        (void)t1_restore(ports);
    }
    koza_report.done = HEADSET_DONE;
    if (usb)
        report();
    port_end();
    fpu_restore(cpacr);
    // Standalone: the session ended on a fault or on request; start the
    // stock firmware on this power-up.
    standalone_end();
}

void koza_usb_main(void);
__attribute__((section(".entry"))) void koza_usb_main(void) {
    session();
}
