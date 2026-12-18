#ifndef KOZA_DAC_H
#define KOZA_DAC_H
#include "output.h"

// One session. Requests express intent only. A board adapter supplies observations.
enum dac_request {
    DAC_OFF,
    DAC_ASSERT_MUTE,
    DAC_PREPARE_MUTED,
    DAC_RELEASE_MUTE,
    DAC_PLAY,
    DAC_FADE,
    DAC_DRAIN,
    DAC_REASSERT_MUTE,
    DAC_SHUT_DOWN,
    DAC_FINISHED,
    DAC_EMERGENCY
};

enum dac_event {
    DAC_APPROVED,
    DAC_MUTED,
    DAC_STABLE_WITH_SILENCE,
    DAC_UNMUTED,
    DAC_STOP,
    DAC_DRAINED,
    DAC_POWERED_DOWN,
    DAC_FAILURE
};

struct dac {
    struct output level;
    enum dac_request request;
};

// Zero-initialize. The owner must report missing acknowledgements as DAC_FAILURE.
enum dac_request dac_event_apply(struct dac *dac, enum dac_event event);
bool dac_render(struct dac *dac, struct stereo block[PCM_BLOCK], size_t count, unsigned gain_q15);
#endif
