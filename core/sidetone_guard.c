#include "sidetone_guard.h"

void sidetone_guard_loud(struct sidetone_guard *g, uint32_t now) {
    g->loud_ms = now;
}

void sidetone_guard_muted(struct sidetone_guard *g, uint8_t level, uint32_t now) {
    if (g->restored && now - g->restored_ms < SIDETONE_GUARD_STRIKE_MS &&
        g->strikes < SIDETONE_GUARD_STRIKES)
        ++g->strikes;
    g->restored = false;
    g->muted_ms = now;
    g->loud_ms = now;
    g->level = level;
}

uint8_t sidetone_guard_restore(struct sidetone_guard *g, uint32_t now) {
    if (!g->level || g->strikes >= SIDETONE_GUARD_STRIKES ||
        now - g->loud_ms < SIDETONE_GUARD_QUIET_MS)
        return 0;
    const uint8_t level = g->level;
    g->level = 0;
    g->restored = true;
    g->restored_ms = now;
    return level;
}

void sidetone_guard_reset(struct sidetone_guard *g) {
    *g = (struct sidetone_guard){0};
}
