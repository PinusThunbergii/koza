#ifndef KOZA_SIDETONE_GUARD_H
#define KOZA_SIDETONE_GUARD_H
// When the howl guard has muted the sidetone, turn it back on after the
// microphone has been quiet for a while: a shout mutes it as a howl does,
// and the user should not have to step the level again. A sidetone muted
// again soon after a restore is a strike; after SIDETONE_GUARD_STRIKES the
// guard leaves it off until the user chooses a level. Times in milliseconds.
#include <stdbool.h>
#include <stdint.h>

enum {
    SIDETONE_GUARD_QUIET_MS = 2000,   // no loud sample for this long
    SIDETONE_GUARD_STRIKE_MS = 10000, // a mute this soon after a restore is a strike
    SIDETONE_GUARD_STRIKES = 3,
};

struct sidetone_guard {
    uint32_t loud_ms, muted_ms, restored_ms;
    uint8_t strikes, level; // the level to restore, 0 if none
    bool restored;
};

// The microphone had a loud sample (half of full scale or more).
void sidetone_guard_loud(struct sidetone_guard *g, uint32_t now);
// The howl guard muted the sidetone at this level.
void sidetone_guard_muted(struct sidetone_guard *g, uint8_t level, uint32_t now);
// The level to turn back on now, or 0. Call with a monotonic clock.
uint8_t sidetone_guard_restore(struct sidetone_guard *g, uint32_t now);
// The user chose a level: start again.
void sidetone_guard_reset(struct sidetone_guard *g);
#endif
