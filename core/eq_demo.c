#include "eq_demo.h"

// Split around 193 Hz, 493 Hz and 2.21 kHz. Keep all sections running
// so a change of preset never starts with empty filter history.
static int32_t lowpass(int32_t *q, int32_t x, int32_t divisor) {
    *q += (x * 256 - *q) / divisor;
    return *q / 256;
}

static int16_t filter(int32_t q[3], int32_t x, enum demo_mode mode) {
    int32_t bass = lowpass(q, x, 40);
    int32_t lower = lowpass(q + 1, x, 16);
    int32_t upper = lowpass(q + 2, x, 4);
    // Fixed trims match RMS on the reference phrase. Q12, stereo linked.
    int32_t y;
    switch (mode) {
    case DEMO_BASS:
        y = 3774 * bass + 515 * x;
        break;
    case DEMO_VOICE:
        y = 4767 * (upper - lower) + 572 * x;
        break;
    case DEMO_TREBLE:
        y = 8806 * (x - upper) + 1761 * x;
        break;
    default:
        y = 2467 * x;
        break;
    }
    y /= 4096;
    return (int16_t)(y > DEMO_LIMIT ? DEMO_LIMIT : y < -DEMO_LIMIT ? -DEMO_LIMIT : y);
}

enum demo_mode demo_render(struct eq_demo *demo, struct stereo block[PCM_BLOCK]) {
    const unsigned end = DEMO_FRAMES * DEMO_END;
    for (unsigned i = 0; i < PCM_BLOCK; ++i) {
        if (demo->frames == end) {
            block[i] = (struct stereo){0};
            continue;
        }
        // Ignore an arbitrary number of host padding frames before the clip.
        if (!demo->frames && !block[i].left && !block[i].right)
            continue;
        enum demo_mode mode = (enum demo_mode)(demo->frames / DEMO_FRAMES);
        block[i].left = filter(demo->history[0], block[i].left, mode);
        block[i].right = filter(demo->history[1], block[i].right, mode);
        ++demo->frames;
    }
    return (enum demo_mode)(demo->frames / DEMO_FRAMES);
}
