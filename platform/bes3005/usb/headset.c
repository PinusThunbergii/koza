// koza-headset: USB audio in both directions through the codec duplex engine.
// The analog output gate stays closed in this build (milestone M1).
// T1 warm handoff only. The caller supplies a stack below 0x2000a000 and an
// independent reset deadline longer than KOZA_SESSION_MS plus 3 s of reporting.
#include "../engine.h"
#include "analog.h"
#include "capture.h"
#include "headset.h"
#include "port.h"

#ifndef KOZA_SESSION_MS
#define KOZA_SESSION_MS 20000u
#endif
enum { REPORT_MS = 2500 };

struct headset_report koza_report;

const uint16_t *headset_string(void) {
    // String descriptor: ten space-separated hex words, see headset.h.
    static uint16_t text[1 + 10 * 9];
    struct engine_stats st;
    engine_stats(&st);
    const uint32_t words[10] = {engine_status(), t1_analog_status(), st.rx_blocks,    st.tx_blocks,
                                st.underruns,    st.dropped,         st.rate_updates, st.fifo,
                                st.step,         koza_report.loops};
    unsigned n = 1;
    for (unsigned w = 0; w < 10; w++) {
        for (int shift = 28; shift >= 0; shift -= 4)
            text[n++] = (uint16_t)"0123456789abcdef"[(words[w] >> shift) & 15u];
        if (w < 9)
            text[n++] = ' ';
    }
    text[0] = (uint16_t)(0x0300u | (2u * n));
    return text;
}

// 0x187f takes the sidetone from the unused ADC channel 1: no sidetone.
static const struct engine_config config = {
    .adc_cfg = 0x187f, .mic_gain = 4096, .dac_gain = 0xfffef};

static void serve(uint32_t until_ms, bool audio) {
    while (port_ms() < until_ms) {
        port_task();
        if (audio) {
            engine_poll();
            capture_poll();
            if (engine_status()) {
                (void)t1_gate(false);
                return;
            }
        }
        ++koza_report.loops;
    }
}

static void wait_ms(uint32_t ms) {
    const uint32_t end = port_ms() + ms;
    while (port_ms() < end) {
    }
}

static bool run(void) {
    // USB first: dcd_init keeps the bus detached for 250 ms, longer than the
    // TX chain runs unattended. The host enumerates only after the engine runs.
    if (!port_start()) {
        koza_report.usb = 1;
        return false;
    }
    const bool audio = t1_analog_begin() && engine_start(&config);
    // On a failed start, stay connected long enough for the host to read the
    // serial number, which carries the fault codes.
    serve(audio ? KOZA_SESSION_MS : port_ms() + REPORT_MS, audio);
    // Leave the bus before the teardown so the host never sees a stalled device.
    port_connect(false);
    return true;
}

// Reconnect once more so the host reads the final counters as the serial number.
static void report(void) {
    wait_ms(250);
    port_connect(true);
    serve(port_ms() + REPORT_MS, false);
    port_connect(false);
}

void koza_usb_main(void);
__attribute__((section(".entry"))) void koza_usb_main(void) {
    port_begin();
    koza_report = (struct headset_report){.magic = HEADSET_MAGIC};
    const bool usb = run();
    koza_report.ms = port_ms();
    engine_stats(&koza_report.stats);
    engine_stop();
    t1_analog_end();
    koza_report.engine = engine_status();
    koza_report.analog = t1_analog_status();
    koza_report.done = HEADSET_DONE;
    if (usb)
        report();
}
