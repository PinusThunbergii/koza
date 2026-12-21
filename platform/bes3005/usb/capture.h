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
// Noise reduction on the recording (core/noise_gate.h); off by default.
void capture_noise(bool on);
bool capture_noise_on(void);
#ifdef KOZA_USB_44100
// The board consumes 44 or 45 stereo frames synchronously. NULL signals a bad packet.
void playback_packet(const int16_t *stereo, unsigned frames);
#endif
#endif
