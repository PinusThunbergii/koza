#ifndef KOZA_EQUALIZER_H
#define KOZA_EQUALIZER_H
#include "button.h"
#include "gesture.h"
#include "pcm.h"

enum preset { EQ_FLAT, EQ_WARM, EQ_CLEAR, EQ_COUNT };
struct equalizer {
    struct button key;
    struct gesture_state gesture;
    enum preset preset;
    int32_t low[2];
    int32_t warm, clear;
    uint16_t events;
};

// Zero initialization selects flat. Keep the selection across stream boundaries.
void eq_key(struct equalizer *eq, bool down, uint32_t ms);
void eq_start(struct equalizer *eq);
// Any number of frames: a USB packet holds 6 at high speed.
void eq_render(struct equalizer *eq, struct stereo *frames, unsigned count);
#endif
