#ifndef KOZA_USB_HEADSET_H
#define KOZA_USB_HEADSET_H
#include "../engine.h"
#include <stdbool.h>
#include <stdint.h>

// Read by the bench after the call returns. Locate it by its ELF symbol.
enum { HEADSET_MAGIC = 0x4b5a4853, HEADSET_DONE = 0x444f4e45 };
struct headset_report {
    uint32_t magic;
    uint32_t engine;  // first engine fault, 0 if none
    uint32_t analog;  // first analog fault, 0 if none
    uint32_t usb;     // 1: the USB stack did not start
    uint32_t ms;      // session length
    uint32_t loops;   // polling iterations
    uint32_t variant; // latency build: filter variant in use, 1-based
    struct engine_stats stats;
    uint32_t taps;  // key taps seen
    uint32_t media; // double presses << 8 | holds
    uint32_t level; // transparency level, 0 = off; 0xff if the pads were not ours
    uint32_t done;  // written last
};
extern struct headset_report koza_report;

// Called by the session (app/main.c), in this order. headset_begin: the
// capture path, the noise mode, the stored settings and the start level
// (pads: the key and LED pads are ours). headset_engine_config: the codec
// engine's start values. Every loop while audio runs: headset_inline_keys
// before capture_poll, then headset_controls with the ms since audio started.
// headset_leaving: the host asked a standalone session to end.
void headset_begin(bool pads);
struct engine_config headset_engine_config(void);
void headset_inline_keys(void);
void headset_controls(uint32_t since_start);
bool headset_leaving(void);
// The settings writer has no flash operation in flight (always true in a
// build without stored settings); flash updates start only then.
bool headset_flash_idle(void);
// Playback volume from the USB feature unit: linear gain, 32768 = full
// volume, 0 = muted. Applied to the DAC digital gain below a fixed ceiling.
void headset_volume(uint32_t q15);
// The playback clock the host sets (usb/audio_clock.c): false for a rate the
// codec does not take.
bool headset_play_rate(uint32_t hz);
uint32_t headset_play_hz(void);
// Send one consumer-control report (a usage, 0 = released) on the HID
// interface. False while the previous report is still pending or the
// interface is not configured.
bool headset_media_send(uint16_t usage);
// The equalizer preset the host selected (core/equalizer.h), 0 = flat.
uint32_t headset_eq(void);
// Select an equalizer preset (ignored if out of range).
void headset_set_eq(uint32_t preset);
// Transparency level from the host (HID feature report 3): 0 off, 1 +6 dB,
// 2 +12 dB, 3 +18 dB. A request is applied on the next poll, as a key tap
// is; out-of-range requests are ignored. headset_transparency reads the
// level in force, 0xff if the session has no key and LED pads. In standalone
// builds HEADSET_LEAVE ends the session and starts the stock firmware.
enum { HEADSET_LEVELS = 4, HEADSET_PRESETS = 3, HEADSET_LEAVE = 0xee };
void headset_set_transparency(uint32_t level);
uint32_t headset_transparency(void);
// Mains hum filter on the recording (HID feature report 5, core/mic_filter.h):
// 1 on, 0 off. On from the start; a request is applied on the next poll.
void headset_set_filter(uint32_t on);
uint32_t headset_filter(void);
// Noise reduction on the recording (HID report 6): 0 off, 1 the level gate,
// 2 spectral suppression in builds that have it; other values are ignored.
void headset_set_noise(uint32_t mode);
uint32_t headset_noise(void);
// USB string descriptor HEADSET_COUNTERS, readable while the session runs and
// in the short reconnect after it:
// engine fault, analog fault, RX blocks, TX blocks, underruns (count, capped
// at 255, | TX block of the last one << 8), dropped
// frames, TX rate updates, mean playback queue depth (| capture restarts,
// << 16, see capture_restarts in capture.h), TX step, howl blocks
// (| sidetone mutes << 16),
// filter variant | equalizer preset << 16, loop count, DAC gain word, and double presses << 24 |
// holds
// << 16 | key taps << 8 | transparency level, in hex.
// No descriptor refers to it; read it by index.
// HEADSET_SERIAL is the serial number, "KOZA" and the unit's calibration CRC
// in hex. It never changes: the host keys the device's name and settings on
// it, and after a bus reset treats a changed serial as new firmware.
enum { HEADSET_SERIAL = 4, HEADSET_COUNTERS = 5 };
const uint16_t *headset_serial(void);
const uint16_t *headset_counters(void);
#endif
