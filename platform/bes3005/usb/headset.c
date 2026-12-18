// koza-headset: USB audio in both directions through the codec duplex engine.
// Without KOZA_HEADSET_OUTPUT the analog output gate stays closed (M1). With
// it, this unit's DRE words are applied, the gate opens once the engine has
// run cleanly for GATE_MS, and the codec sidetone is on (M2).
// T1 warm handoff only. The caller supplies a stack below 0x2000a000 and an
// independent reset deadline longer than KOZA_SESSION_MS plus 3 s of reporting.
#include "../engine.h"
#include "analog.h"
#include "capture.h"
#include "headset.h"
#include "port.h"
#include "volume.h"

#ifndef KOZA_SESSION_MS
#define KOZA_SESSION_MS 20000u
#endif
#ifdef KOZA_HEADSET_OUTPUT
enum { OUTPUT = 1 };
#else
enum { OUTPUT = 0 };
#endif
#ifdef KOZA_HEADSET_LATENCY
enum { LATENCY = 1 }; // louder playback for an acoustic measurement on the table
#else
enum { LATENCY = 0 };
#endif
#if defined(KOZA_HEADSET_LATENCY) || defined(KOZA_HEADSET_AB)
enum { MUTED_START = 1 }; // the schedule sets the sidetone
#else
enum { MUTED_START = 0 };
#endif
// A dry run sets KOZA_GATE_MS beyond the session so the gate never opens.
#ifndef KOZA_GATE_MS
#define KOZA_GATE_MS 200u
#endif
enum { REPORT_MS = 2500, GATE_MS = KOZA_GATE_MS };

struct headset_report koza_report;

// Playback gain at full USB volume, 4096 = 0 dB. 258 is -24 dB, 24 dB above
// the fixed -48 dB of the earlier builds; raise it only after a listening run.
#ifndef KOZA_DAC_CEILING
#define KOZA_DAC_CEILING 258u
#endif
#ifdef KOZA_USB_MIXER
static uint32_t dac_word; // muted until the host sets the volume
#else
static uint32_t dac_word = 0xfffef;
#endif

void headset_volume(uint32_t q15) {
    if (LATENCY)
        return; // the measurement keeps its fixed gain
    dac_word = volume_dac_word(q15, KOZA_DAC_CEILING);
    if (engine_running())
        (void)engine_dac_gain(dac_word);
}

const uint16_t *headset_string(void) {
    // String descriptor: thirteen space-separated hex words, see headset.h.
    static uint16_t text[1 + 13 * 9];
    struct engine_stats st;
    engine_stats(&st);
    const uint32_t words[13] = {
        engine_status(),     t1_analog_status(), st.rx_blocks, st.tx_blocks, st.underruns,
        st.dropped,          st.rate_updates,    st.fifo,      st.step,      st.howl,
        koza_report.variant, koza_report.loops,  dac_word};
    unsigned n = 1;
    for (unsigned w = 0; w < 13; w++) {
        for (int shift = 28; shift >= 0; shift -= 4)
            text[n++] = (uint16_t)"0123456789abcdef"[(words[w] >> shift) & 15u];
        if (w < 12)
            text[n++] = ' ';
    }
    text[0] = (uint16_t)(0x0300u | (2u * n));
    return text;
}

// 0x187f takes the sidetone from the unused ADC channel 1: no sidetone.
// 0x1067 takes it from channel 0 with gain code 12, +12 dB (bits 3-7,
// 36 - 2 * code dB), heard on T1 from about +6 dB.
// DAC digital gain: signed 20-bit, 4096 = 0 dB by the SDK, written negated as
// the stock firmware does. 0xfffef (-17) is about -48 dB; the latency build
// uses 0xffe00 (-512, -18 dB) so that played noise reaches the microphone.
static struct engine_config config(void) {
    return (struct engine_config){.adc_cfg = MUTED_START ? 0x10ff
                                             : OUTPUT    ? 0x1067
                                                         : 0x187f,
                                  .mic_gain = 4096,
                                  .dac_gain = LATENCY ? 0xffe00 : dac_word};
}

#if defined(KOZA_HEADSET_LATENCY) || defined(KOZA_HEADSET_AB)
#define KOZA_HEADSET_SCHEDULE
// A diagnostic schedule of codec configurations, each held for its own time
// from the start of audio: DAC half-band bypass bits, the ADC config with the
// sidetone gain, and the matching TX step divider. Sidetone codes (bits 3-7,
// 36 - 2 * code dB): 31 = mute (0x10ff), 27 = -18 dB (0x10df), 12 = +12 dB
// (0x1067). The bypass settings match the SDK's low-latency 96 and 192 kHz
// DAC rows; on T1 they shorten the playback path by 0.43 and 0.63 ms.
struct step {
    uint16_t dac_bits, adc_cfg;
    uint8_t shift;
    uint16_t ms;
};
#ifdef KOZA_HEADSET_LATENCY
// Earbud fixed to the microphone, played white noise: the sidetone stays
// muted for 8 s while the TX rate control settles (before that the TX step
// strays by hundreds of ppm), then sidetone and muted pairs follow in each
// filter configuration. -12 dB howled there (T1).
static const struct step steps[] = {
    {0, 0x10ff, 0, 8000},      // settle
    {0, 0x10df, 0, 5000},      // -18 dB, default filters
    {0, 0x10ff, 0, 5000},      // muted, default filters
    {0x0800, 0x10ff, 1, 5000}, // muted, DAC HBF3 bypassed (96 kHz)
    {0x0800, 0x10df, 1, 5000}, // -18 dB, DAC HBF3 bypassed
    {0x1800, 0x10df, 2, 5000}, // -18 dB, DAC HBF2 and HBF3 bypassed (192 kHz)
    {0x1800, 0x10ff, 2, 5000}, // muted, DAC HBF2 and HBF3 bypassed
};
#else
// Listening comparison in the ears, host silent: the sidetone at +12 dB with
// default filters (A), DAC HBF3 bypassed (B), HBF2 and HBF3 bypassed (C), and
// A again, each for 5 s. A 0.7 s muted gap marks each change and hides the
// filter switch.
static const struct step steps[] = {
    {0, 0x10ff, 0, 1200},      // gate opens at 200 ms
    {0, 0x1067, 0, 5000},      // A
    {0x0800, 0x10ff, 1, 700},  // gap
    {0x0800, 0x1067, 1, 5000}, // B
    {0x1800, 0x10ff, 2, 700},  // gap
    {0x1800, 0x1067, 2, 5000}, // C
    {0, 0x10ff, 0, 700},       // gap
    {0, 0x1067, 0, 5000},      // A again
    {0, 0x10ff, 0, 1000},      // muted to the end
};
#endif
enum { STEPS = sizeof steps / sizeof steps[0] };

#ifndef KOZA_STEP_SCALE
#define KOZA_STEP_SCALE 1u // the simulation shortens the schedule
#endif

static void schedule(uint32_t since_start) {
    unsigned n = 0;
    for (uint32_t end = steps[0].ms / KOZA_STEP_SCALE; n + 1 < STEPS && since_start >= end;
         end += steps[n].ms / KOZA_STEP_SCALE)
        n++;
    if (n + 1 == koza_report.variant)
        return;
    koza_report.variant = n + 1;
    (void)engine_variant(steps[n].dac_bits, steps[n].adc_cfg, steps[n].shift);
}
#endif

static void serve(uint32_t until_ms, bool audio) {
    const uint32_t began = port_ms(), gate_at = began + GATE_MS;
    bool open = false;
    while (port_ms() < until_ms) {
        port_task();
        if (audio) {
            engine_poll();
            capture_poll();
            if (engine_status()) {
                (void)t1_gate(false);
                return;
            }
            if (OUTPUT && !open && port_ms() >= gate_at && !(open = t1_gate(true)))
                return;
#ifdef KOZA_HEADSET_SCHEDULE
            // Timed from the start of audio, so a dry run steps too.
            schedule(port_ms() - began);
#endif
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
    const struct engine_config start = config();
    const bool audio = t1_analog_begin(OUTPUT) && engine_start(&start);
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
    // Section 5b: the gate closes before the DMA chains run out.
    (void)t1_gate(false);
    engine_stop();
    t1_analog_end();
    koza_report.engine = engine_status();
    koza_report.analog = t1_analog_status();
    koza_report.done = HEADSET_DONE;
    if (usb)
        report();
}
