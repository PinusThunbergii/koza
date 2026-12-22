// koza-headset: USB audio in both directions through the codec duplex engine.
// Without KOZA_HEADSET_OUTPUT the analog output gate stays closed (M1). With
// it, this unit's DRE words are applied, the gate opens once the engine has
// run cleanly for GATE_MS, and the codec sidetone is on (M2).
// T1 warm handoff only. The caller supplies a stack below 0x2000a000 and an
// independent reset deadline longer than KOZA_SESSION_MS plus 3 s of reporting.
#include "../engine.h"
#include "../ispi.h"
#include "analog.h"
#include "button.h"
#include "dre.h"
#include "capture.h"
#include "gesture.h"
#include "headset.h"
#include "mic_filter.h"
#include "mic_key.h"
#include "sidetone_guard.h"
#include "mic_pcm.h"
#include "capture_pcm.h"
#include "io.h"
#include "pads.h"
#include "port.h"
#include "volume.h"
#ifdef KOZA_SETTINGS
#include "../flash.h"
#include "equalizer.h"
#include "settings.h"
#endif
#ifdef KOZA_STANDALONE
#include "../boot/boot.h"
#include "../boot/cold.h"
#endif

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

// Playback gain at full USB volume, 4096 = 0 dB. 1704 (-7.6 dB) is 6 dB above
// the -25.5 dB cap written into this T1's stock firmware, translated from the
// stock table's scale, where 0 dB is a magnitude of about 16,100
// (docs/hardware.md). At 258 and then 852 the listener found full volume too
// quiet and asked for 6 dB more.
#ifndef KOZA_DAC_CEILING
#define KOZA_DAC_CEILING 1704u
#endif
#ifdef KOZA_USB_MIXER
static uint32_t dac_word; // set from the speaker control before the engine starts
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

static uint32_t settings_byte(void);
static uint32_t inline_count(void);

static void hex(uint16_t *out, uint32_t word) {
    for (int shift = 28; shift >= 0; shift -= 4)
        *out++ = (uint16_t)"0123456789abcdef"[(word >> shift) & 15u];
}

const uint16_t *headset_serial(void) {
    // "KOZA" and the unit's calibration CRC: the same in every session, so the
    // host keeps the device's name and its stored volumes.
    static uint16_t serial[1 + 12] = {0x0300u | 26u, 'K', 'O', 'Z', 'A'};
    hex(&serial[5], T1_UNIT_CRC);
    return serial;
}

const uint16_t *headset_counters(void) {
    // String descriptor: fourteen space-separated hex words, see headset.h.
    // bLength is one byte: 2 * (1 + 14 * 9 - 1) = 252 bytes fit.
    enum { WORDS = 14 };
    _Static_assert(2 * (1 + WORDS * 9 - 1) <= 255, "string descriptor length");
    static uint16_t text[1 + WORDS * 9];
    struct engine_stats st;
    engine_stats(&st);
    const uint32_t words[WORDS] = {
        engine_status(), t1_analog_status(), st.rx_blocks, st.tx_blocks,
        st.underruns > 255u ? 255u | st.last_underrun << 8 : st.underruns | st.last_underrun << 8,
        st.dropped, st.rate_updates, st.fifo, st.step, st.howl,
        // A small variant leaves bits 8-15 to the in-line key presses.
        (koza_report.variant < 0x100u ? koza_report.variant | inline_count() << 8
                                      : koza_report.variant) |
            headset_eq() << 16 | settings_byte() << 24,
        koza_report.loops, dac_word,
        (koza_report.media & 0xffffu) << 16 | (koza_report.taps & 0xffu) << 8 | koza_report.level};
    unsigned n = 1;
    for (unsigned w = 0; w < WORDS; w++) {
        hex(&text[n], words[w]);
        n += 8;
        if (w + 1 < WORDS)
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
// Transparency: a key tap steps the codec sidetone through off, +6, +12 and
// +18 dB (ADC config codes 31, 15, 12, 9 from channel 0); the RGB LED shows
// the level: off, blue, green, red. The session starts at +12 dB. +18 dB was
// dropped after a quiet listening run and restored when +12 dB was too weak
// under loud music. The howl guard may mute the sidetone; the level then
// reads off until the microphone has been quiet for 2 s, when it comes back
// (core/sidetone_guard.h). The key and LEDs need the pads from t1_begin.
static const uint16_t transparency[] = {0x10ff, 0x107f, 0x1067, 0x104f};
enum { LEVELS = sizeof transparency / sizeof transparency[0], START_LEVEL = 2, NO_PADS = 0xff };
_Static_assert((unsigned)LEVELS == (unsigned)HEADSET_LEVELS, "transparency levels");
static uint8_t level_request = NO_PADS;   // from the host, NO_PADS if none
static uint8_t start_level = START_LEVEL; // the stored level in a build with settings
static const struct t1_ports ports = {(volatile uint32_t *)0x40001000u,
                                      (volatile uint32_t *)0x4000d000u};
static struct button key;
static struct gesture_state gestures = {.long_hold = true};
// Media keys: a double press is Play/Pause, a hold is Next Track. Each sends
// the usage, then a release, as separate HID reports.
enum { PLAY_PAUSE = 0xcd, NEXT_TRACK = 0xb5 };
static uint16_t media_pending;
static bool media_down;

static void media(void) {
    if (!media_pending && !media_down)
        return;
    if (!headset_media_send(media_down ? 0 : media_pending))
        return;
    if (!media_down)
        media_pending = 0;
    media_down = !media_down;
}

static void show_level(void) {
    static const uint8_t colours[LEVELS] = {0, 1, 2, 4};
    board_rgb(colours[koza_report.level]);
}

#ifdef KOZA_SETTINGS
// What the user chose last; the howl guard's mute is not a choice.
static struct settings wanted;
#endif
// The in-line key holds the sidetone off; the level applies when it ends.
static bool inline_quiet;
// Turns the sidetone back on after the howl guard muted it (core/sidetone_guard.h).
static struct sidetone_guard guard;
static bool mic_loud; // a sample at half of full scale since the last loop

static void set_level(uint32_t level) {
    sidetone_guard_reset(&guard);
    if (!OUTPUT || inline_quiet || engine_sidetone(transparency[level])) {
        koza_report.level = level;
        show_level();
#ifdef KOZA_SETTINGS
        wanted.level = (uint8_t)level;
#endif
    }
}

#ifdef KOZA_STANDALONE
// Level HEADSET_LEAVE ends the session: the chip resets into the stock
// firmware, so the bench reaches its loader without a replug.
static volatile bool leave;
#endif
void headset_set_transparency(uint32_t level) {
    if (level < LEVELS)
        level_request = (uint8_t)level;
#ifdef KOZA_STANDALONE
    if (level == HEADSET_LEAVE)
        leave = true;
#endif
}

uint32_t headset_transparency(void) {
    return koza_report.level;
}

// The hum filter on the recording is on from the start; a host request is
// applied on the next poll. NO_REQUEST once applied.
enum { NO_REQUEST = 0xff };
// On by default. It was off from 2026-12-19 to 2026-12-21 because the codec
// IIR saturated the capture after power-up: IIR_A runs all eight stages and
// the unused ones held random memory (the engine now writes them).
#ifndef KOZA_HUM_FILTER
#define KOZA_HUM_FILTER 1
#endif
static uint8_t filter_request = KOZA_HUM_FILTER;
// Noise reduction on the recording by default: the gate from 2026-12-22,
// spectral suppression in the builds that have it from 2026-12-22 (02:40).
#ifndef KOZA_NOISE_MODE
#ifdef KOZA_SPECTRAL_NS
#define KOZA_NOISE_MODE CAPTURE_SPECTRAL
#else
#define KOZA_NOISE_MODE CAPTURE_GATE
#endif
#endif

void headset_set_filter(uint32_t on) {
    if (on <= 1) {
        filter_request = (uint8_t)on;
#ifdef KOZA_SETTINGS
        wanted.hum = (uint8_t)on;
#endif
    }
}

uint32_t headset_filter(void) {
    return engine_mic_filtered();
}

void headset_set_noise(uint32_t mode) {
    if (capture_noise(mode)) {
#ifdef KOZA_SETTINGS
        wanted.noise = (uint8_t)mode;
#endif
    }
}

uint32_t headset_noise(void) {
    return capture_noise_mode();
}

static void filter(void) {
    if (filter_request != NO_REQUEST && engine_running()) {
        (void)engine_mic_filter(filter_request);
        filter_request = NO_REQUEST;
    }
}

#ifdef KOZA_SETTINGS
// Settings kept in flash (core/settings.h, platform/bes3005/flash.h): the
// transparency level the user chose, the equalizer preset, the hum filter and
// the noise gate.
// A record is written SAVE_MS after the last change, one step per loop pass:
// an erase or a program starts, the loop polls the flash status until it is
// done (a 4 KB erase takes tens of milliseconds), then the record is read
// back. After FAILS_MAX failed records, or if the controller is in a mode the
// driver does not handle, nothing more is written in this session.
enum { SAVE_MS = 3000, ERASE_MS = 1000, PROGRAM_MS = 50, FAILS_MAX = 3 };
enum save_step { SAVE_IDLE, SAVE_ERASING, SAVE_PROGRAMMING, SAVE_OFF };
static const struct settings_limits limits = {LEVELS, EQ_COUNT};
static struct settings saved, seen;
static uint32_t record[SETTINGS_WORDS];
static unsigned next_slot, fails, writes;
static enum save_step save_step;
static uint32_t changed_ms, step_ms;
static bool loaded, usable;

// Kept out of koza_usb_main, whose code must fit the start region.
__attribute__((noinline)) static void settings_load(void) {
    uint32_t mode, timing;
    usable = flash_usable(&mode, &timing);
    wanted = (struct settings){START_LEVEL, EQ_FLAT, KOZA_HUM_FILTER, KOZA_NOISE_MODE};
    loaded = settings_find((const uint32_t *)(0x38000000u + FLASH_SETTINGS), &limits, &wanted,
                           &next_slot);
    saved = seen = wanted;
    save_step = usable ? SAVE_IDLE : SAVE_OFF;
    start_level = wanted.level;
    headset_set_eq(wanted.eq);
    filter_request = wanted.hum;
    if (!capture_noise(wanted.noise))
        wanted.noise = (uint8_t)capture_noise_mode();
}

// Live report byte: loaded | usable << 1 | off << 2 | writes << 3 (to 31).
static uint32_t settings_report(void) {
    return (uint32_t)loaded | (uint32_t)usable << 1 | (uint32_t)(save_step == SAVE_OFF) << 2 |
           (writes > 31u ? 31u : writes) << 3;
}

static bool program_next(uint32_t now) {
    if (!flash_program(FLASH_SETTINGS + 16u * next_slot, record, SETTINGS_WORDS))
        return false;
    save_step = SAVE_PROGRAMMING;
    step_ms = now;
    return true;
}

static void failed(void) {
    save_step = ++fails >= FAILS_MAX ? SAVE_OFF : SAVE_IDLE;
}

__attribute__((noinline)) static void settings_poll(void) {
    const uint32_t now = port_ms();
    const struct settings current = {wanted.level, (uint8_t)headset_eq(), wanted.hum, wanted.noise};
    if (!settings_equal(&current, &seen)) {
        seen = current;
        changed_ms = now;
    }
    switch (save_step) {
    case SAVE_IDLE:
        if (settings_equal(&seen, &saved) || now - changed_ms < SAVE_MS)
            return;
        settings_encode(&seen, record);
        if (next_slot < SETTINGS_SLOTS) {
            if (!program_next(now))
                failed();
        } else if (flash_erase_settings()) {
            save_step = SAVE_ERASING;
            step_ms = now;
        } else {
            failed();
        }
        return;
    case SAVE_ERASING:
        if (flash_busy()) {
            if (now - step_ms > ERASE_MS)
                save_step = SAVE_OFF; // the flash never finished
            return;
        }
        next_slot = 0;
        if (!program_next(now))
            failed();
        return;
    case SAVE_PROGRAMMING: {
        if (flash_busy()) {
            if (now - step_ms > PROGRAM_MS)
                save_step = SAVE_OFF;
            return;
        }
        const volatile uint32_t *got = FLASH_UNCACHED(FLASH_SETTINGS + 16u * next_slot);
        bool same = true;
        for (unsigned i = 0; i < SETTINGS_WORDS; i++)
            same = same && got[i] == record[i];
        ++next_slot; // a bad record stays and is skipped
        if (!same) {
            failed();
            return;
        }
        saved = (struct settings){(uint8_t)record[1], (uint8_t)(record[1] >> 8),
                                  (uint8_t)(record[1] >> 16), (uint8_t)(record[1] >> 24)};
        ++writes;
        save_step = SAVE_IDLE;
        return;
    }
    case SAVE_OFF:
        return;
    }
}
#endif

// The in-line key on the microphone (core/mic_key.h), read from every
// completed RX block whether or not the host records: a tap is Play/Pause,
// a double press Next Track, a hold the next transparency level and a long
// hold the next preset. The recording to the host is muted while the key is
// down and for INLINE_MUTE_MS after, which hides both clicks: the capture
// path converts blocks at least 20 ms after they complete.
enum { INLINE_MUTE_MS = 300, INLINE_BLOCKS_MAX = 4 };
static struct mic_key inline_key;
static struct gesture_state inline_gestures = {.long_hold = true};
static uint32_t inline_block, inline_offset, inline_up_ms;
static bool inline_started, inline_pressed, inline_was_down;
static uint8_t inline_presses; // live report, word 10 bits 8-15

static void inline_scan(const volatile uint32_t *words, unsigned from, unsigned to) {
    for (unsigned i = from; i < to; i++) {
        const int16_t x = mic_pcm(words[i], MIC_PCM_PLAIN);
        mic_loud |= x >= 16384 || x <= -16384; // the howl guard's level, 1 << 18 of 20 bits
        (void)mic_key_sample(&inline_key, x);
    }
}

__attribute__((noinline)) static void inline_keys(void) {
    const uint32_t active = capture_active_block();
    if (active == UINT32_MAX)
        return;
    if (!inline_started || active - inline_block > CAPTURE_SLOTS / 2) {
        inline_started = true; // start, or the loop fell behind: skip to now
        inline_block = active;
        inline_offset = 0;
    }
    // Completed blocks first, then the active block as far as the DMA has
    // written it: the loop passes every few tens of microseconds, so a press
    // is seen within a fraction of a millisecond.
    for (unsigned n = 0; n < INLINE_BLOCKS_MAX && inline_block != active; n++) {
        inline_scan(capture_slot(inline_block % CAPTURE_SLOTS), inline_offset, CAPTURE_WORDS);
        ++inline_block;
        inline_offset = 0;
    }
    if (inline_block == active) {
        const uint32_t written = capture_written();
        if (written > inline_offset) {
            inline_scan(capture_slot(active % CAPTURE_SLOTS), inline_offset, written);
            inline_offset = written;
        }
    }
    const uint32_t now = port_ms();
    if (inline_key.down) {
        if (!inline_was_down)
            ++inline_presses;
        inline_up_ms = now;
        inline_pressed = true;
    }
    inline_was_down = inline_key.down;
    // The press click reaches the ears through the codec's sidetone: it is
    // cut at the first suspicious rise (a rejected one turns it back on
    // MIC_KEY_CONFIRM samples later) and stays off until INLINE_MUTE_MS after
    // the release, which hides the release click.
    const bool quiet = inline_key.down || mic_key_suspect(&inline_key) ||
                       (inline_pressed && now - inline_up_ms < INLINE_MUTE_MS);
#ifndef KOZA_INLINE_NO_MUTE // diagnostic: keep the key's waveform in the recording
    capture_hold(quiet);
#endif
    if (OUTPUT && quiet != inline_quiet && koza_report.level != NO_PADS && !MUTED_START) {
        if (quiet)
            (void)engine_sidetone(transparency[0]);
        inline_quiet = quiet;
        if (!quiet && !engine_sidetone(transparency[koza_report.level])) {
            koza_report.level = 0;
            show_level();
        }
    }
    const enum gesture gesture = gesture_sample(&inline_gestures, inline_key.down, now);
    if (gesture == GESTURE_TAP || gesture == GESTURE_DOUBLE) {
        if (!media_pending && !media_down) {
            media_pending = gesture == GESTURE_TAP ? PLAY_PAUSE : NEXT_TRACK;
            koza_report.media += gesture == GESTURE_TAP ? 0x100u : 1u;
        }
    } else if (gesture == GESTURE_HOLD) {
        if (koza_report.level != NO_PADS && !MUTED_START)
            set_level((koza_report.level + 1) % LEVELS);
    } else if (gesture == GESTURE_LONG) {
        headset_set_eq((headset_eq() + 1u) % HEADSET_PRESETS);
    }
}

// Out of line: the start region holds koza_usb_main and what it inlines.
__attribute__((noinline)) static void keys(void) {
    if (koza_report.level == NO_PADS || MUTED_START)
        return;
    const uint32_t now = port_ms();
    if (mic_loud) {
        sidetone_guard_loud(&guard, now);
        mic_loud = false;
    }
    if (OUTPUT && koza_report.level && !inline_quiet &&
        engine_adc_cfg() != transparency[koza_report.level]) {
        sidetone_guard_muted(&guard, (uint8_t)koza_report.level, now);
        koza_report.level = 0; // the howl guard muted the sidetone
        show_level();
    }
    if (OUTPUT && !koza_report.level && !inline_quiet) {
        const uint8_t back = sidetone_guard_restore(&guard, now);
        if (back && engine_sidetone(transparency[back])) {
            koza_report.level = back;
            show_level();
        }
    }
    if (level_request != NO_PADS) {
        set_level(level_request);
        level_request = NO_PADS;
    }
    (void)button_sample(&key, board_pressed(), now);
    const enum gesture gesture = gesture_sample(&gestures, key.stable, now);
    if (gesture == GESTURE_LONG)
        headset_set_eq((headset_eq() + 1u) % HEADSET_PRESETS);
    if (gesture == GESTURE_DOUBLE || gesture == GESTURE_HOLD) {
        media_pending = gesture == GESTURE_DOUBLE ? PLAY_PAUSE : NEXT_TRACK;
        koza_report.media += gesture == GESTURE_DOUBLE ? 0x100u : 1u;
    }
    if (gesture != GESTURE_TAP)
        return;
    ++koza_report.taps;
    set_level((koza_report.level + 1) % LEVELS);
}

static struct engine_config config(void) {
    return (struct engine_config){.adc_cfg = MUTED_START ? 0x10ff
                                             : OUTPUT    ? transparency[start_level]
                                                         : 0x187f,
                                  .mic_gain = 4096,
                                  .dac_gain = LATENCY ? 0xffe00 : dac_word,
                                  .mic_iir = mic_filter,
                                  .mic_stages = MIC_FILTER_STAGES};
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

#ifdef KOZA_STANDALONE
// Started by the flash switch: keep its watchdog fed, and once the host has
// configured the device and the engine has run cleanly for HEALTHY_MS, clear
// the attempt bit so the next power-up starts Koza again. Not healthy by
// HEALTHY_BY_MS, for example because USB never came up after a cold start,
// stop feeding: the watchdog reset then starts the stock firmware.
enum { HEALTHY_MS = 3000, HEALTHY_BY_MS = 10000 };
static void standalone(uint32_t began, bool audio) {
    static bool healthy;
    if (!healthy && audio && !engine_status() && port_mounted() &&
        port_ms() - began >= HEALTHY_MS) {
        boot_mode_change(0, BOOT_ATTEMPT);
        healthy = true;
    }
    if (healthy || port_ms() < HEALTHY_BY_MS)
        watchdog_feed();
}
#else
static void standalone(uint32_t began, bool audio) {
    (void)began;
    (void)audio;
}
#endif

#ifdef KOZA_STANDALONE
// Diagnostic trail for starts without the bench: the stage reached, then at
// the end the whole report, in RAM that the next start leaves alone (the
// stock firmware keeps 0x20026400-0x20026f1f on T1); the bench reads it from its loader.
#define TRAIL ((volatile uint32_t *)0x20026c00u) // 169 words, below the switch trail at 0x20026f00
enum { TRAIL_MAGIC = 0x4b5a4b31u };              // "1KZK"
static void stage(uint32_t n) {
    TRAIL[0] = TRAIL_MAGIC;
    TRAIL[1] = n;
}
static void trail_report(void) {
    const volatile uint32_t *r = (const volatile uint32_t *)&koza_report;
    for (unsigned i = 0; i < sizeof koza_report / 4; i++)
        TRAIL[2 + i] = r[i];
}
// At entry, to compare the state the update loader leaves with the bench
// loader's: the ISPI controller, then through it the USB PHY, the PMU and both
// analog pages (16-bit words packed in pairs), the USB core and the CMU.
static uint32_t probe_failed;
static uint16_t probe_read(uint8_t reg) {
    uint16_t v = 0;
    if (!ispi_read(reg, &v))
        probe_failed++;
    return v;
}
static unsigned probe_regs(unsigned at, enum ispi_device device, uint8_t first, unsigned count) {
    if (!ispi_select(device))
        probe_failed += 0x10000u;
    for (unsigned i = 0; i < count; i += 2) {
        const uint32_t lo = probe_read((uint8_t)(first + i));
        TRAIL[at++] = lo | (uint32_t)probe_read((uint8_t)(first + i + 1)) << 16;
    }
    return at;
}
__attribute__((noinline)) static void snapshot(void) {
    static const uint8_t raw[] = {0, 1, 3, 4, 5, 6, 7, 9};
    for (unsigned i = 0; i < sizeof raw; i++)
        TRAIL[22 + i] = ispi_raw(raw[i]);
    probe_failed = ispi_setup() ? 0 : 0x1000000u;
    unsigned at = probe_regs(33, ISPI_PHY, 0x00, 36);
    at = probe_regs(at, ISPI_PMU, 0x00, 64);
    if (!ispi_select(ISPI_ANALOG) || !ispi_write(0x60, 0xa000))
        probe_failed += 0x100000u;
    at = probe_regs(at, ISPI_ANALOG, 0x61, 48);
    if (!ispi_write(0x60, 0xa010))
        probe_failed += 0x100000u;
    at = probe_regs(at, ISPI_ANALOG, 0x61, 48);
    if (!ispi_write(0x60, 0xa000) || !ispi_select(ISPI_PHY))
        probe_failed += 0x100000u;
    static const uint16_t usb[] = {0x000, 0x008, 0x00c, 0x010, 0x040, 0x044,
                                   0x048, 0x04c, 0x800, 0x804, 0x808, 0xe00};
    for (unsigned i = 0; i < sizeof usb / sizeof usb[0]; i++)
        TRAIL[at++] = *(volatile const uint32_t *)(0x40180000u + usb[i]);
    for (unsigned i = 0x58 / 4; i <= 0xac / 4; i++)
        TRAIL[at++] = *(volatile const uint32_t *)(0x40000000u + 4 * i);
    TRAIL[32] = probe_failed;
    TRAIL[30] = timer0_sample();
    TRAIL[31] = timer0_sample();
}
// Outside the entry function: the start area of the image is full. Word 165
// of the trail: bit 0 the clocks were set up, bit 1 the PHY is ok, bit 2 the
// analog words were written; words 166-168 the PMU, page 1 and page 0 words
// that read back wrong.
__attribute__((noinline)) static void cold_start(void) {
    snapshot();
    const bool clocks = cold_clocks();
    const bool phy = cold_phy();
    uint32_t bad[3];
    const bool analog = cold_analog(bad);
    TRAIL[165] = (uint32_t)clocks | (uint32_t)phy << 1 | (uint32_t)analog << 2;
    for (unsigned i = 0; i < 3; i++)
        TRAIL[166 + i] = bad[i];
}
#else
static void stage(uint32_t n) {
    (void)n;
}
#endif

static void serve(uint32_t until_ms, bool audio) {
    const uint32_t began = port_ms(), gate_at = began + GATE_MS;
    bool open = false;
    while (port_ms() < until_ms) {
#ifdef KOZA_STANDALONE
        if (leave)
            break;
#endif
        standalone(began, audio);
        port_task();
        if (audio) {
            engine_poll();
            inline_keys(); // before capture_poll, so that its mute covers the press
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
            filter();
            keys();
            media();
#ifdef KOZA_SETTINGS
            settings_poll();
#endif
        }
        ++koza_report.loops;
    }
}

static void wait_ms(uint32_t ms) {
    const uint32_t end = port_ms() + ms;
    while (port_ms() < end) {
        standalone(0, false);
    }
}

static bool run(void) {
    // USB first: dcd_init keeps the bus detached for 250 ms, longer than the
    // TX chain runs unattended. The host enumerates only after the engine runs.
    if (!port_start()) {
        koza_report.usb = 1;
        return false;
    }
    stage(3);
#ifdef KOZA_USB_MIXER
    // The speaker control's start value (unmuted, 0 dB), for hosts that never
    // set it, such as Android. Declared here: speaker.h needs TinyUSB.
    void speaker_apply(void);
    speaker_apply();
#endif
    const struct engine_config start = config();
    const bool analog = t1_analog_begin(OUTPUT);
    stage(analog ? 4 : 0x14);
    const bool audio = analog && engine_start(&start);
    stage(audio ? 5 : 0x15);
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
    static const uint32_t ranges[][2] = {{0x20000400u, 0x20005f00u}, {0x20018000u, 0x20028000u}};
    uint32_t fails = 0, first = 0;
    for (unsigned pass = 0; pass < 2; pass++) {
        for (unsigned r = 0; r < 2; r++)
            for (uint32_t a = ranges[r][0]; a < ranges[r][1]; a += 4)
                *(volatile uint32_t *)a = pass ? ~a : a;
        for (unsigned r = 0; r < 2; r++)
            for (uint32_t a = ranges[r][0]; a < ranges[r][1]; a += 4)
                if (*(volatile uint32_t *)a != (pass ? ~a : a)) {
                    if (!fails++)
                        first = (a - 0x20000000u) >> 10;
                }
    }
    return (fails > 0xffffu ? 0xffffu : fails) | first << 16;
}
#endif

void koza_usb_main(void);
__attribute__((section(".entry"))) void koza_usb_main(void) {
#ifdef KOZA_STANDALONE_ARM
    // RAM test of the standalone build: arm what the flash switch would.
    boot_mode_change(BOOT_ATTEMPT, 0);
    watchdog_start();
#endif
#ifdef KOZA_STANDALONE
    cold_start();
#endif
    stage(1);
    port_begin();
    koza_report = (struct headset_report){.magic = HEADSET_MAGIC};
#ifdef KOZA_HEADSET_MEMTEST
    koza_report.variant = memtest();
#endif
    // The key needs its pull-up and the LEDs their outputs. Without the
    // loader's pad state, run without them.
    const bool pads = t1_begin(ports);
    stage(pads ? 2 : 0x12);
    capture_init();
    capture_noise(KOZA_NOISE_MODE); // a stored setting overrides it
#ifdef KOZA_SETTINGS
    settings_load();
#endif
    koza_report.level = pads ? start_level : NO_PADS;
    if (pads)
        show_level();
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
#ifdef KOZA_STANDALONE
    // The session ended on a fault: start the stock firmware on this power-up.
    stage(6);
    trail_report();
    boot_mode_change(BOOT_ATTEMPT, 0);
    chip_reset();
#endif
}

static uint32_t settings_byte(void) {
#ifdef KOZA_SETTINGS
    return settings_report();
#else
    return 0;
#endif
}

static uint32_t inline_count(void) {
    return inline_presses;
}
