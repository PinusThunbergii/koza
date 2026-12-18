#ifndef KOZA_EQ_DEMO_H
#define KOZA_EQ_DEMO_H
#include "pcm.h"

// A single table-top comparison at 48 kHz, independent of the manual presets.
enum demo_mode { DEMO_FLAT, DEMO_BASS, DEMO_VOICE, DEMO_TREBLE, DEMO_END };
enum { DEMO_FRAMES = 48000 * 5, DEMO_LIMIT = 25369 };
struct eq_demo {
    unsigned frames;
    int32_t history[2][3];
};
enum demo_mode demo_render(struct eq_demo *demo, struct stereo block[PCM_BLOCK]);
#endif
