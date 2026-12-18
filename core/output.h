#ifndef KOZA_OUTPUT_H
#define KOZA_OUTPUT_H
#include "pcm.h"

// One owner, initially zero. A fault requires a fresh stream.
enum { OUTPUT_UNITY = 32768, OUTPUT_RAMP_FRAMES = 960 };
struct output {
    uint16_t gain_q15;
    uint16_t target_q15;
    uint16_t initial_q15;
    uint16_t progress;
    bool fault;
};

// Change the digital target over 20 ms at 48 kHz. Zero requests a fade to silence.
bool output_target(struct output *state, unsigned gain_q15);
// Fail closed on a short block or transport failure. Already queued DMA is separate.
void output_abort(struct output *state);
bool output_render(struct output *state, struct stereo block[PCM_BLOCK], size_t valid_frames);
#endif
