#ifndef KOZA_CADENCE_H
#define KOZA_CADENCE_H
#include <stdbool.h>
#include <stdint.h>

// One measurement every 128 consecutive service slots. Zero-initialize once.
enum { CADENCE_SLOTS = 128, CADENCE_NOMINAL = 768 };
struct cadence {
    uint32_t window_frames;
    uint32_t phase;
};

// Only update at a window boundary. An outlier retains the last good estimate.
bool cadence_observe(struct cadence *state, uint32_t measured_frames);
uint32_t cadence_next(struct cadence *state);
#endif
