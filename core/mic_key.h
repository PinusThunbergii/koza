#ifndef KOZA_MIC_KEY_H
#define KOZA_MIC_KEY_H
// The headset's in-line key, which shorts the microphone. On T1 (with the
// codec's high-pass and hum filters on, 2026-12-21) a press is a jump from
// the noise to near +full scale within two samples, decaying over about 4 ms;
// while held the capture is flat; the release is a bouncy swing below
// -20000. Samples are PCM16 at 48 kHz, before the microphone gain.
#include <stdbool.h>
#include <stdint.h>

enum {
    MIC_KEY_JUMP = 16000, // rise within two samples
    MIC_KEY_PEAK = 20000, // and the level it reaches
    MIC_KEY_HOLD = 6000,  // the level the decay stays above
    MIC_KEY_CONFIRM = 32, // for this many samples after the peak
    MIC_KEY_RELEASE = -12000,
    MIC_KEY_DEAD = 9600,     // samples after a release with no new press (200 ms)
    MIC_KEY_STUCK = 1440000, // a press longer than 30 s is dropped
};

struct mic_key {
    int16_t prev[2];
    uint16_t confirm; // samples left to confirm a press
    uint32_t count;   // samples down, or dead samples left after a release
    bool down;
};

// A rise that may be the key: set from the jump until it is confirmed or
// rejected (MIC_KEY_CONFIRM samples), so the sidetone can be cut at once.
static inline bool mic_key_suspect(const struct mic_key *k) {
    return k->confirm != 0;
}

// Feed one sample; returns whether the key is down.
bool mic_key_sample(struct mic_key *k, int16_t x);
#endif
