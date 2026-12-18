#ifndef KOZA_CAPTURE_STATS_H
#define KOZA_CAPTURE_STATS_H
#include <stdbool.h>
#include <stdint.h>

// Diagnostic profile only. All fields are per IN session, owned by USB polling.
struct capture_stats {
    uint32_t session, packets, startup, starved, supplied, zero_packets, zero_runs;
    uint32_t overruns, skipped_packets, invalid, retries, rejected, active, submitted;
};
extern struct capture_stats capture_stats;
void capture_stats_reset(uint32_t session);
void capture_stats_packet(const int16_t *samples);
#endif
