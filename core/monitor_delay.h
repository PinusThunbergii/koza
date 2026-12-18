#ifndef KOZA_MONITOR_DELAY_H
#define KOZA_MONITOR_DELAY_H

#include <stdbool.h>
#include <stdint.h>

// Optional bench measurement, no microphone return path. TX and RX
// timestamps share a 48 kHz frame counter. The marker starts at TX
// frame DELAY_LEAD relative to the beginning of the RX window.
enum {
    DELAY_CHIPS = 127,
    DELAY_MARKER = DELAY_CHIPS * 8,
    DELAY_LEAD = 48,
    DELAY_SEARCH = 960,
    DELAY_WINDOW = DELAY_LEAD + DELAY_MARKER + DELAY_SEARCH
};

enum delay_status { DELAY_WEAK, DELAY_CLIPPED, DELAY_RANGE, DELAY_AMBIGUOUS, DELAY_OK };
struct delay_peak {
    enum delay_status status;
    unsigned frames;
    bool inverted;
};

// Dimensionless template in [-2, 2]. Playback gain is outside the estimator.
void monitor_delay_marker(int8_t marker[DELAY_MARKER]);
// Call after DMA stops. Consumes and clears one signed 20-bit input window.
struct delay_peak monitor_delay_measure(int32_t samples[DELAY_WINDOW]);
// Require three consistent observations. Zero means no reliable estimate.
unsigned monitor_delay_consensus(const struct delay_peak peaks[3]);
#endif
