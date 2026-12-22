// koza-headset controls: the transparency level, the T1 key and the in-line
// key, media keys, the hum filter and noise mode, stored settings, and the
// counters the host reads. The session around them is app/main.c.
// This unit's DRE words are applied, the output gate opens (app/main.c), and
// the codec sidetone is on.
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
#include "update.h"
#endif

struct headset_report koza_report;

// Playback gain at full USB volume, 4096 = 0 dB. 1704 (-7.6 dB) is 6 dB above
// the -25.5 dB cap written into this T1's stock firmware, translated from the
// stock table's scale, where 0 dB is a magnitude of about 16,100
// (docs/hardware.md). At 258 and then 852 the listener found full volume too
// quiet and asked for 6 dB more.
enum { DAC_CEILING = 1704 };
static uint32_t dac_word; // set from the speaker control before the engine starts

void headset_volume(uint32_t q15) {
    dac_word = volume_dac_word(q15, DAC_CEILING);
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
        st.dropped, st.rate_updates, (st.fifo & 0xffffu) | capture_restarts() << 16, st.step,
        st.howl,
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
// Transparency: holding the T1 key steps the codec sidetone through off, +6,
// +12 and +18 dB (ADC config codes 31, 15, 12, 9 from channel 0); the RGB LED shows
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
static struct button key;
// The T1 key (docs/controls.md): a tap is the next equalizer preset, a hold
// (0.65 s, at once) the next transparency level.
static struct gesture_state gestures;
// Media keys, from the in-line key. Each sends the usage, then a release, as
// separate HID reports.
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

// A preset change, from the key or the host, lights the LED in the preset's
// colour for PRESET_SHOW_MS: flat white, warm yellow, clear cyan, none of
// them a transparency colour. Then the LED shows the level again.
enum { PRESET_SHOW_MS = 1000 };
static uint32_t preset_seen, preset_until;
static bool preset_lit;

static void show_level(void) {
    static const uint8_t colours[LEVELS] = {0, 1, 2, 4}; // off, blue, green, red
    if (!preset_lit)
        board_rgb(colours[koza_report.level]);
}

static void show_preset(uint32_t now) {
    static const uint8_t colours[HEADSET_PRESETS] = {7, 6, 3}; // white, yellow, cyan
    const uint32_t preset = headset_eq();
    if (preset != preset_seen) {
        preset_seen = preset;
        preset_lit = true;
        preset_until = now + PRESET_SHOW_MS;
        board_rgb(colours[preset]);
    } else if (preset_lit && (int32_t)(now - preset_until) >= 0) {
        preset_lit = false;
        show_level();
    }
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
    if (inline_quiet || engine_sidetone(transparency[level])) {
        koza_report.level = level;
        show_level();
#ifdef KOZA_SETTINGS
        wanted.level = (uint8_t)level;
#endif
    }
}

// Level HEADSET_LEAVE ends the session. Started from flash, the chip then
// resets into the stock firmware; loaded into RAM, Koza returns to the
// bench loader, which ends its sessions this way.
static volatile bool leave;
void headset_set_transparency(uint32_t level) {
    if (level < LEVELS)
        level_request = (uint8_t)level;
    if (level == HEADSET_LEAVE)
        leave = true;
}
bool headset_leaving(void) {
    return leave;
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
enum { HUM_FILTER = 1 };
static uint8_t filter_request = HUM_FILTER;
// Noise reduction on the recording by default: the gate from 2026-12-22,
// spectral suppression from 2026-12-22 (02:40).
enum { NOISE_MODE = CAPTURE_SPECTRAL };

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

static void settings_load(void) {
    uint32_t mode, timing;
    usable = flash_usable(&mode, &timing);
    wanted = (struct settings){START_LEVEL, EQ_FLAT, HUM_FILTER, NOISE_MODE};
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

static void settings_poll(void) {
    const uint32_t now = port_ms();
    const struct settings current = {wanted.level, (uint8_t)headset_eq(), wanted.hum, wanted.noise};
    if (!settings_equal(&current, &seen)) {
        seen = current;
        changed_ms = now;
    }
    switch (save_step) {
    case SAVE_IDLE:
        // A flash update owns the flash for the rest of the session.
        if (update_active() || settings_equal(&seen, &saved) || now - changed_ms < SAVE_MS)
            return;
        settings_encode(&seen, record);
        if (next_slot < SETTINGS_SLOTS) {
            if (!program_next(now))
                failed();
        } else if (flash_erase(FLASH_SETTINGS)) {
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
// a hold (0.65 s, at once) Next Track (docs/controls.md). The recording to the host is muted while
// the key is down and for INLINE_MUTE_MS after, which hides both clicks: the capture path converts
// blocks at least 20 ms after they complete.
enum { INLINE_MUTE_MS = 300, INLINE_BLOCKS_MAX = 4 };
static struct mic_key inline_key;
static struct gesture_state inline_gestures;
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

void headset_inline_keys(void) {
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
    capture_hold(quiet);
    if (quiet != inline_quiet && koza_report.level != NO_PADS) {
        if (quiet)
            (void)engine_sidetone(transparency[0]);
        inline_quiet = quiet;
        if (!quiet && !engine_sidetone(transparency[koza_report.level])) {
            koza_report.level = 0;
            show_level();
        }
    }
    const enum gesture gesture = gesture_sample(&inline_gestures, inline_key.down, now);
    if (gesture == GESTURE_TAP || gesture == GESTURE_HOLD) {
        if (!media_pending && !media_down) {
            media_pending = gesture == GESTURE_TAP ? PLAY_PAUSE : NEXT_TRACK;
            koza_report.media += gesture == GESTURE_TAP ? 0x100u : 1u;
        }
    }
}

static void keys(void) {
    if (koza_report.level == NO_PADS)
        return;
    const uint32_t now = port_ms();
    if (mic_loud) {
        sidetone_guard_loud(&guard, now);
        mic_loud = false;
    }
    if (koza_report.level && !inline_quiet && engine_adc_cfg() != transparency[koza_report.level]) {
        sidetone_guard_muted(&guard, (uint8_t)koza_report.level, now);
        koza_report.level = 0; // the howl guard muted the sidetone
        show_level();
    }
    if (!koza_report.level && !inline_quiet) {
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
    show_preset(now);
    (void)button_sample(&key, board_pressed(), now);
    const enum gesture gesture = gesture_sample(&gestures, key.stable, now);
    if (gesture == GESTURE_TAP) {
        ++koza_report.taps;
        headset_set_eq((headset_eq() + 1u) % HEADSET_PRESETS);
    }
    if (gesture != GESTURE_HOLD)
        return;
    set_level((koza_report.level + 1) % LEVELS);
}

struct engine_config headset_engine_config(void) {
    return (struct engine_config){.adc_cfg = transparency[start_level],
                                  .mic_gain = 4096,
                                  .dac_gain = dac_word,
                                  .mic_iir = mic_filter,
                                  .mic_stages = MIC_FILTER_STAGES};
}

void headset_begin(bool pads) {
    capture_init();
    capture_noise(NOISE_MODE); // a stored setting overrides it
#ifdef KOZA_SETTINGS
    settings_load();
#endif
    koza_report.level = pads ? start_level : NO_PADS;
    preset_seen = headset_eq(); // the start preset is not shown
    preset_lit = false;
    if (pads)
        show_level();
}

void headset_controls(uint32_t since_start) {
    (void)since_start;
    filter();
    keys();
    media();
#ifdef KOZA_SETTINGS
    settings_poll();
#endif
}

bool headset_flash_idle(void) {
#ifdef KOZA_SETTINGS
    return save_step == SAVE_IDLE || save_step == SAVE_OFF;
#else
    return true;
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
