#include "tone.h"
#include <assert.h>
#include <math.h>

static void start(struct tone *tone) {
    assert(dac_event_apply(&tone->dac, DAC_APPROVED) == DAC_ASSERT_MUTE);
    assert(dac_event_apply(&tone->dac, DAC_MUTED) == DAC_PREPARE_MUTED);
    assert(dac_event_apply(&tone->dac, DAC_STABLE_WITH_SILENCE) == DAC_RELEASE_MUTE);
    assert(dac_event_apply(&tone->dac, DAC_UNMUTED) == DAC_PLAY);
}

static void rejected(struct tone *tone) {
    struct stereo block[PCM_BLOCK];
    for (unsigned i = 0; i < PCM_BLOCK; ++i)
        block[i] = (struct stereo){1, -1};
    assert(!tone_render(tone, block));
    assert(tone->dac.request == DAC_EMERGENCY);
    for (unsigned i = 0; i < PCM_BLOCK; ++i)
        assert(!block[i].left && !block[i].right);
}

static void verify(enum tone_channel channel) {
    struct tone tone = {.channel = channel};
    start(&tone);
    struct stereo block[PCM_BLOCK];
    int peak = 0;
    for (unsigned b = 0; b < 500; ++b) {
        struct tone failed = tone;
        dac_event_apply(&failed.dac, DAC_FAILURE);
        rejected(&failed);
        assert(tone_render(&tone, block));
        assert(tone.dac.request == (b < 480 ? DAC_PLAY : b < 499 ? DAC_FADE : DAC_DRAIN));
        for (unsigned i = 0; i < 48; ++i) {
            unsigned n = b * 48 + i;
            int value = channel == TONE_LEFT ? block[i].left : block[i].right;
            assert((channel == TONE_LEFT ? block[i].right : block[i].left) == 0);
            double envelope = n < 960 ? (n + 1) / 960.0 : n >= 23040 ? (23999 - n) / 960.0 : 1.0;
            double expected = 128.0 * envelope * sin(2.0 * acos(-1.0) * 440.0 * n / 48000.0);
            assert(fabs(value - expected) < 2.01);
            assert(value >= -127 && value <= 127);
            if (value > peak)
                peak = value;
        }
    }
    assert(peak == 127 && !block[47].left && !block[47].right);
    struct tone exhausted = tone;
    rejected(&exhausted);
    assert(dac_event_apply(&tone.dac, DAC_DRAINED) == DAC_REASSERT_MUTE);
    assert(dac_event_apply(&tone.dac, DAC_MUTED) == DAC_SHUT_DOWN);
    assert(dac_event_apply(&tone.dac, DAC_POWERED_DOWN) == DAC_FINISHED);
}

int main(void) {
    verify(TONE_LEFT);
    verify(TONE_RIGHT);
    struct tone idle = {.channel = TONE_LEFT};
    rejected(&idle);
    struct tone bad = {0};
    start(&bad);
    rejected(&bad);
    struct tone loud = {.channel = TONE_LEFT};
    start(&loud);
    loud.dac.level.gain_q15 = 129;
    rejected(&loud);
    struct tone missing = {.channel = TONE_RIGHT};
    start(&missing);
    assert(!tone_render(&missing, NULL));
    assert(missing.dac.request == DAC_EMERGENCY);
    return 0;
}
