#ifndef KOZA_MIC_KEY_H
#define KOZA_MIC_KEY_H
// The headset's in-line key, which shorts the microphone. On T1 (with the
// codec's high-pass and hum filters on, 2026-12-21) a press is a jump from a
// quiet microphone to near +full scale within two samples. It falls below
// 1000 within about 1.5 ms, swings to about -9000 and settles within 10 ms
// to a few thousand, then to silence. While held the capture is flat; the
// release is a bouncy swing below -20000. Loud music that clips the
// microphone also jumps rail to rail, but it was loud before the jump and
// stays loud after it (T1 recording, 2026-12-21). With the hum filter off
// the press stays at full scale for about 6 ms and decays slowly, about 9500
// at 10 ms and 1250 at 20 ms (2026-12-22), hence the settle check from 20 ms. Samples are
// PCM16 at 48 kHz, before the microphone gain.
#include <stdbool.h>
#include <stdint.h>

enum {
    MIC_KEY_JUMP = 16000,      // rise within two samples
    MIC_KEY_PEAK = 20000,      // and the level it reaches
    MIC_KEY_HOLD = 6000,       // the level the first decay stays above
    MIC_KEY_CONFIRM = 32,      // for this many samples after the peak
    MIC_KEY_LOUD = 16000,      // no sample this loud
    MIC_KEY_BEFORE = 960,      // in the 20 ms before the jump
    MIC_KEY_SETTLED = 6000,    // and none this loud
    MIC_KEY_SETTLE_FROM = 960, // from 20 ms after the jump
    MIC_KEY_SETTLE = 1920,     // until 40 ms, when the press counts
    MIC_KEY_RELEASE = -12000,
    MIC_KEY_DEAD = 9600,     // samples after a release with no new press (200 ms)
    MIC_KEY_STUCK = 1440000, // a press longer than 30 s is dropped
};

struct mic_key {
    int16_t prev[2];
    uint16_t quiet;   // samples since the last loud one, up to MIC_KEY_BEFORE
    uint16_t pending; // samples since a jump that may be the key, 0 if none
    uint32_t count;   // samples down, or dead samples left after a release
    bool down;
};

// A jump that may be the key: set from the jump until it is confirmed or
// rejected (at most MIC_KEY_SETTLE samples), so the sidetone can be cut at
// once.
static inline bool mic_key_suspect(const struct mic_key *k) {
    return k->pending != 0;
}

// Feed one sample; returns whether the key is down.
bool mic_key_sample(struct mic_key *k, int16_t x);
#endif
