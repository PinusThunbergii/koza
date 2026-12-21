#include "sidetone_guard.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    struct sidetone_guard g = {0};
    // Nothing to restore before a mute.
    assert(!sidetone_guard_restore(&g, 100000));
    // A shout: muted at level 2, loud for another 1.5 s, then quiet.
    uint32_t t = 1000;
    sidetone_guard_muted(&g, 2, t);
    for (uint32_t ms = 0; ms <= 1500; ms += 5)
        sidetone_guard_loud(&g, t + ms);
    assert(!sidetone_guard_restore(&g, t + 1500 + SIDETONE_GUARD_QUIET_MS - 1));
    assert(sidetone_guard_restore(&g, t + 1500 + SIDETONE_GUARD_QUIET_MS) == 2);
    assert(!sidetone_guard_restore(&g, t + 60000)); // once
    // A shout long after a restore is not a strike.
    t += 60000;
    sidetone_guard_muted(&g, 2, t);
    assert(!g.strikes);
    assert(sidetone_guard_restore(&g, t + SIDETONE_GUARD_QUIET_MS) == 2);
    // A howl: muted again within 80 ms of each restore. Three strikes and
    // the sidetone stays off.
    t += SIDETONE_GUARD_QUIET_MS;
    unsigned restores = 0;
    for (unsigned n = 0; n < 10; n++) {
        t += 80;
        sidetone_guard_muted(&g, 2, t);
        t += SIDETONE_GUARD_QUIET_MS;
        restores += sidetone_guard_restore(&g, t) != 0;
    }
    assert(restores == SIDETONE_GUARD_STRIKES - 1 && g.strikes == SIDETONE_GUARD_STRIKES);
    assert(!sidetone_guard_restore(&g, t + 600000));
    // The user steps the level: restoring works again.
    sidetone_guard_reset(&g);
    sidetone_guard_muted(&g, 3, t);
    assert(sidetone_guard_restore(&g, t + SIDETONE_GUARD_QUIET_MS) == 3);
    // The clock wraps.
    sidetone_guard_reset(&g);
    sidetone_guard_muted(&g, 1, UINT32_MAX - 500);
    assert(!sidetone_guard_restore(&g, 1000));
    assert(sidetone_guard_restore(&g, SIDETONE_GUARD_QUIET_MS) == 1);
    puts("PASS sidetone guard: restores after quiet, once per mute, stops after three quick "
         "re-mutes, starts again on a user choice");
    return 0;
}
