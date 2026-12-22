#ifndef KOZA_PCM_H
#define KOZA_PCM_H

#include <stdint.h>

// 48 kHz playback in codec blocks of PCM_BLOCK stereo frames (1 ms).
enum { PCM_BLOCK = 48 };

struct stereo {
    int16_t left;
    int16_t right;
};

#endif
