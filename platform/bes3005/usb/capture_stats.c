#include "capture_stats.h"

struct capture_stats capture_stats;
static unsigned zeros;

void capture_stats_reset(uint32_t session) {
    capture_stats = (struct capture_stats){.session = session};
    zeros = 0;
}

// A missing packet breaks a source run. A complete all-zero source packet is valid.
void capture_stats_packet(const int16_t *samples) {
    ++capture_stats.packets;
    if (!samples) {
        zeros = 0;
        if (capture_stats.supplied)
            ++capture_stats.starved;
        else
            ++capture_stats.startup;
        return;
    }
    ++capture_stats.supplied;
    bool empty = true;
    for (unsigned i = 0; i < 48; i++) {
        if (samples[i]) {
            empty = false;
            zeros = 0;
        } else if (++zeros == 48) {
            ++capture_stats.zero_runs;
        }
    }
    if (empty)
        ++capture_stats.zero_packets;
}
