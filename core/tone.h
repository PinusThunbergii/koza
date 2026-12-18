#ifndef KOZA_TONE_H
#define KOZA_TONE_H
#include "dac.h"

enum tone_channel { TONE_LEFT = 1, TONE_RIGHT };
enum { TONE_BLOCKS = 500, TONE_GAIN_Q15 = 128 };

// One zero-initialized diagnostic session per channel. The owner supplies
// DAC acknowledgements and must signal DAC_FAILURE on transport timeout.
struct tone {
    struct dac dac;
    enum tone_channel channel;
    unsigned blocks;
};

// Start only after DAC_PLAY. Returns true for each valid block, including
// the last fade block. At DAC_DRAIN the owner must finish DAC shutdown.
bool tone_render(struct tone *tone, struct stereo block[PCM_BLOCK]);
#endif
