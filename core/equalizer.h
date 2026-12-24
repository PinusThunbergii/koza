#ifndef KOZA_EQUALIZER_H
#define KOZA_EQUALIZER_H
#include "button.h"
#include "gesture.h"
#include "pcm.h"

enum preset { EQ_FLAT, EQ_WARM, EQ_CLEAR, EQ_COUNT };
// warm and clear are the weights, 0 to 1, of the two mixes; low is the
// one-pole history per channel. On T1 this runs on the FPU (single
// precision holds a 24-bit sample exactly).
struct equalizer {
    struct button key;
    struct gesture_state gesture;
    enum preset preset;
    float low[2];
    float warm, clear;
    float alpha, slew; // one-pole coefficient, weight step per frame
    uint16_t events;
};

// Zero initialization selects flat at 48 kHz. Keep the selection across
// stream boundaries.
void eq_key(struct equalizer *eq, bool down, uint32_t ms);
// The sample rate, 8 kHz to 384 kHz: the split stays near 243 Hz and a
// preset change slews over 20 ms.
void eq_rate(struct equalizer *eq, uint32_t hz);
void eq_start(struct equalizer *eq);
void eq_render(struct equalizer *eq, struct frame24 *frames, unsigned count);
#endif
