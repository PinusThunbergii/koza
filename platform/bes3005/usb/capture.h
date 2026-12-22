#ifndef KOZA_USB_CAPTURE_H
#define KOZA_USB_CAPTURE_H
#include <stdbool.h>
#include <stdint.h>

// Called once per polling iteration, including when the host has closed IN.
void capture_poll(void);
bool capture_ready(void);
// Zero while closed. Each new IN stream has a different nonzero ID.
uint32_t capture_session(void);

// Polling owner only. Copy one completed 48-sample mono block.
// False means closed, full or invalid input. Never submit an active DMA slot.
bool capture_submit(const int16_t samples[48]);
// Microphone gain, see core/mic_pcm.h: 4096 is the plain conversion, 0 mutes.
void capture_gain(uint32_t gain);
// Mute the recording to the host while set, keeping the gain (the in-line key).
void capture_hold(bool hold);
// Noise reduction on the recording; off by default. CAPTURE_GATE is the
// level gate of core/noise_gate.h, CAPTURE_SPECTRAL the spectral suppression
// of core/spectral_ns.h (only in builds with KOZA_SPECTRAL_NS; elsewhere it
// is refused). Returns false for a mode it does not have.
enum { CAPTURE_NOISE_OFF, CAPTURE_GATE, CAPTURE_SPECTRAL, CAPTURE_NOISE_MODES };
bool capture_noise(uint32_t mode);
uint32_t capture_noise_mode(void);
// Build what the noise modes need before the stream starts: the spectral
// tables take about 40 ms. Enables the FPU in builds with KOZA_SPECTRAL_NS.
void capture_init(void);
// How often the recording stream started over inside a session, by cause;
// each leaves a gap. 0 if never. Bits 0-3 USB fell a whole ring behind the
// DMA and then took packets again (overrun), 4-7 the DMA block counter read invalid, 8-11 the RX
// rate step was refused, 12-13 the suppression fell behind taking blocks in, 14-15 the DMA reached
// a block before its suppressed words were written back. Each count is capped at its field's
// maximum.
uint32_t capture_restarts(void);
#endif
