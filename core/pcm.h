#ifndef KOZA_PCM_H
#define KOZA_PCM_H

#include <stdint.h>

// Codec blocks of PCM_BLOCK stereo frames: 1 ms at 48 kHz, less at the
// higher playback rates.
enum { PCM_BLOCK = 48 };

// PCM16 stereo, as the microphone path and the USB 16-bit format carry it.
struct stereo {
    int16_t left;
    int16_t right;
};

// Playback frame: signed 24-bit samples in bits 23:0, as the codec's 24-bit
// DAC mode takes them (the DAC uses bits 23:4).
struct frame24 {
    int32_t left;
    int32_t right;
};
enum { PCM24_MAX = (1 << 23) - 1, PCM24_MIN = -(1 << 23) };

#endif
