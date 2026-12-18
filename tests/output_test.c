#include "dac.h"
#include <assert.h>
#include <stdio.h>

static void fill(struct stereo *block) {
    for (unsigned i = 0; i < PCM_BLOCK; ++i)
        block[i] = (struct stereo){INT16_MIN, INT16_MAX};
}

static void silent(const struct stereo *block) {
    for (unsigned i = 0; i < PCM_BLOCK; ++i)
        assert(block[i].left == 0 && block[i].right == 0);
}

static void ramp(struct output *s, unsigned target) {
    struct stereo block[PCM_BLOCK];
    const int initial = s->gain_q15;
    for (int n = 0; n < OUTPUT_RAMP_FRAMES; n += PCM_BLOCK) {
        fill(block);
        assert(output_target(s, target));
        assert(output_render(s, block, PCM_BLOCK));
        for (int i = 0; i < PCM_BLOCK; ++i) {
            int gain = initial + ((int)target - initial) * (n + i + 1) / OUTPUT_RAMP_FRAMES;
            assert(block[i].left == -gain);
            assert(block[i].right == INT16_MAX * gain / OUTPUT_UNITY);
        }
    }
    assert(s->gain_q15 == target);
}

static void check_dac(void) {
    struct stereo block[PCM_BLOCK];
    struct dac d = {0};
    const enum dac_event start[] = {DAC_APPROVED, DAC_MUTED, DAC_STABLE_WITH_SILENCE, DAC_UNMUTED};
    for (unsigned i = 0; i < 4; ++i) {
        fill(block);
        assert(dac_render(&d, block, PCM_BLOCK, OUTPUT_UNITY));
        silent(block);
        struct dac stalled = d;
        assert(dac_event_apply(&stalled, DAC_FAILURE) == DAC_EMERGENCY);
        assert(dac_event_apply(&stalled, start[i]) == DAC_EMERGENCY);
        assert(dac_event_apply(&d, start[i]) != DAC_EMERGENCY);
    }
    assert(d.request == DAC_PLAY);
    for (unsigned i = 0; i < 20; ++i) {
        fill(block);
        assert(dac_render(&d, block, PCM_BLOCK, 256));
    }
    assert(block[PCM_BLOCK - 1].left == -256);
    struct dac fault = d;
    assert(!dac_render(&fault, block, PCM_BLOCK - 1, 256));
    silent(block);
    assert(fault.request == DAC_EMERGENCY);
    assert(dac_event_apply(&d, DAC_STOP) == DAC_FADE);
    for (unsigned i = 0; i < 20; ++i) {
        assert(d.request == DAC_FADE);
        fill(block);
        assert(dac_render(&d, block, PCM_BLOCK, OUTPUT_UNITY));
    }
    assert(d.request == DAC_DRAIN && block[PCM_BLOCK - 1].left == 0);
    assert(dac_event_apply(&d, DAC_DRAINED) == DAC_REASSERT_MUTE);
    assert(dac_event_apply(&d, DAC_MUTED) == DAC_SHUT_DOWN);
    assert(dac_event_apply(&d, DAC_POWERED_DOWN) == DAC_FINISHED);
    fill(block);
    assert(dac_render(&d, block, PCM_BLOCK, OUTPUT_UNITY));
    silent(block);
    assert(dac_event_apply(&d, DAC_APPROVED) == DAC_EMERGENCY);
    d = (struct dac){0};
    assert(dac_event_apply(&d, DAC_UNMUTED) == DAC_EMERGENCY);
}

int main(void) {
    check_dac();
    struct output s = {0};
    struct stereo block[PCM_BLOCK];
    fill(block);
    assert(output_render(&s, block, PCM_BLOCK));
    silent(block);
    ramp(&s, OUTPUT_UNITY);
    ramp(&s, 256);
    ramp(&s, 0);
    assert(output_target(&s, OUTPUT_UNITY));
    fill(block);
    assert(output_render(&s, block, PCM_BLOCK));
    assert(s.gain_q15 > 0 && s.gain_q15 < OUTPUT_UNITY);
    ramp(&s, 0);
    for (size_t count = 0; count <= PCM_BLOCK + 1; ++count) {
        if (count == PCM_BLOCK)
            continue;
        s = (struct output){0};
        assert(output_target(&s, 256));
        fill(block);
        assert(!output_render(&s, block, count));
        silent(block);
        assert(!output_target(&s, 256));
        fill(block);
        assert(!output_render(&s, block, PCM_BLOCK));
        silent(block);
    }
    s = (struct output){0};
    assert(!output_target(&s, OUTPUT_UNITY + 1));
    assert(s.fault);
    s = (struct output){0};
    assert(!output_render(&s, NULL, 0));
    assert(s.fault);
    s = (struct output){0};
    ramp(&s, OUTPUT_UNITY);
    output_abort(&s);
    fill(block);
    assert(!output_render(&s, block, PCM_BLOCK));
    silent(block);
    puts("PASS output ramps, reversal, fault latch and block rejection");
}
