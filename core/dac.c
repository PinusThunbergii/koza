#include "dac.h"

static enum dac_request fail(struct dac *dac) {
    output_abort(&dac->level);
    dac->request = DAC_EMERGENCY;
    return dac->request;
}

enum dac_request dac_event_apply(struct dac *dac, enum dac_event event) {
    static const struct {
        enum dac_request from;
        enum dac_event on;
        enum dac_request to;
    } transitions[] = {
        {DAC_OFF, DAC_APPROVED, DAC_ASSERT_MUTE},
        {DAC_ASSERT_MUTE, DAC_MUTED, DAC_PREPARE_MUTED},
        {DAC_PREPARE_MUTED, DAC_STABLE_WITH_SILENCE, DAC_RELEASE_MUTE},
        {DAC_RELEASE_MUTE, DAC_UNMUTED, DAC_PLAY},
        {DAC_PLAY, DAC_STOP, DAC_FADE},
        {DAC_DRAIN, DAC_DRAINED, DAC_REASSERT_MUTE},
        {DAC_REASSERT_MUTE, DAC_MUTED, DAC_SHUT_DOWN},
        {DAC_SHUT_DOWN, DAC_POWERED_DOWN, DAC_FINISHED},
    };
    for (size_t i = 0; i < sizeof transitions / sizeof transitions[0]; ++i) {
        if (transitions[i].from == dac->request && transitions[i].on == event) {
            dac->request = transitions[i].to;
            return dac->request;
        }
    }
    return fail(dac);
}

bool dac_render(struct dac *dac, struct stereo block[PCM_BLOCK], size_t count, unsigned gain_q15) {
    unsigned target = dac->request == DAC_PLAY ? gain_q15 : 0;
    if (dac->request == DAC_EMERGENCY || !output_target(&dac->level, target))
        fail(dac);
    if (!output_render(&dac->level, block, count)) {
        fail(dac);
        return false;
    }
    if (dac->request == DAC_FADE && dac->level.gain_q15 == 0)
        dac->request = DAC_DRAIN;
    return true;
}
