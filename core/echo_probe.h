#ifndef KOZA_ECHO_PROBE_H
#define KOZA_ECHO_PROBE_H
#include "pcm.h"

// Bench diagnostic. One 1.5 s mono phrase at 8 kHz in volatile RAM.
// Caller provides the already limited microphone contribution, no music.
// The slot is cleared as it plays. Always wipe the probe on stop or abort.
enum {
    ECHO_HALF = 1500,
    ECHO_PERIOD = 2 * ECHO_HALF,
    ECHO_RATIO = 6,
    ECHO_GROUPS = PCM_BLOCK / ECHO_RATIO,
    ECHO_SAMPLES = ECHO_GROUPS * ECHO_HALF
};
struct echo_probe {
    uint64_t energy;
    unsigned next;
    int16_t phrase[ECHO_SAMPLES];
};

static inline void echo_clear(volatile struct echo_probe *probe) {
    for (unsigned i = 0; i < ECHO_SAMPLES; i++)
        probe->phrase[i] = 0;
    probe->energy = 0;
    probe->next = 0;
}

// Process one 1 ms block at 48 kHz in place. On failure discard the block,
// mute the output and clear the probe. Energy covers replay samples only.
static inline bool echo_process(struct echo_probe *probe, unsigned phase,
                                struct stereo block[PCM_BLOCK]) {
    if (phase >= ECHO_PERIOD || phase != probe->next)
        return false;
    bool play = phase >= ECHO_HALF;
    if (!phase)
        probe->energy = 0;
    for (unsigned j = 0; j < ECHO_GROUPS; j++) {
        unsigned at = (phase % ECHO_HALF) * ECHO_GROUPS + j;
        struct stereo *group = block + j * ECHO_RATIO;
        int32_t sum = 0;
        if (!play) {
            for (unsigned k = 0; k < ECHO_RATIO; k++) {
                int v = group[k].left;
                if (v != group[k].right || v <= -1024 || v >= 1024)
                    return false;
                sum += v;
            }
            probe->phrase[at] = (int16_t)(sum / ECHO_RATIO);
        }
        int16_t sample = 0;
        if (play) {
            int v = probe->phrase[at];
            probe->phrase[at] = 0;
            if (v <= -1024 || v >= 1024)
                return false;
            // Taper the first and last 10 ms to suppress boundary clicks.
            unsigned edge = at < ECHO_SAMPLES / 2 ? at : ECHO_SAMPLES - 1 - at;
            sample = (int16_t)(edge < 80 ? v * (int)edge / 80 : v);
            probe->energy += (uint32_t)(sample * sample) * ECHO_RATIO;
        }
        for (unsigned k = 0; k < ECHO_RATIO; k++)
            group[k] = (struct stereo){sample, sample};
    }
    probe->next = (phase + 1) % ECHO_PERIOD;
    return true;
}
#endif
