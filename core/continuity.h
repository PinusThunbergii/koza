#ifndef KOZA_CONTINUITY_H
#define KOZA_CONTINUITY_H
#include <stdint.h>

// Digital bench only. Zero-initialize one tracker per observation point.
// A 27-bit frame number spans 46 minutes at 48 kHz. Do not wrap the source.
struct continuity {
    uint32_t frames, next, errors, first_expected, first_seen, silence, padding;
};
void continuity_sample(struct continuity *state, int16_t left, int16_t right);
#endif
