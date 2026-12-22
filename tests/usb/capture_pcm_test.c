#include "capture.h"
#include "capture_stats.h"
#include "capture_pcm.h"
#include <assert.h>
#include <stdio.h>

static uint32_t words[CAPTURE_WORDS], id, active, submitted, source;
static bool ready, race;
uint32_t capture_session(void) {
    return id;
}
bool capture_ready(void) {
    return ready;
}
uint32_t capture_active_block(void) {
    return active;
}
const volatile uint32_t *capture_slot(unsigned slot) {
    assert(slot != active % CAPTURE_SLOTS);
    source = slot;
    if (race)
        ++active;
    return words;
}
bool capture_submit(const int16_t pcm[48]) {
    assert(ready && id);
    assert(pcm[0] == -32768 && pcm[1] == 32767 && pcm[2] == -1 && pcm[3] == 0);
    assert(pcm[4] == (int)(submitted % 40));
    ++submitted;
    return true;
}
int main(void) {
    for (unsigned i = 0; i < 40; i++) {
        uint32_t *p = words + 48 * i;
        p[0] = 0x80000;
        p[1] = 0x7ffff;
        p[2] = 0xfffff;
        p[3] = 15;
        p[4] = i << 4;
    }
    capture_poll();
    id = 1;
    capture_poll();
    active = 2;
    ready = true;
    capture_poll();
    assert(!submitted);
    for (active = 3; active < 103; active++) {
        ready = false;
        capture_poll();
        ready = true;
        for (unsigned i = 0; i < 40; i++)
            capture_poll();
        assert(submitted == (active - 2) * 40 && source == (active - 2) % 4);
    }
    race = true;
    capture_poll();
    assert(submitted == 4000);
    race = false;
    active = 110;
    capture_poll();
    ++id;
    active = 112;
    capture_poll();
    active = 114;
    capture_poll();
    assert(submitted == 4000);
    active = 115;
    capture_poll();
    assert(submitted == 4001 && source == 1);
    active = UINT32_MAX;
    capture_poll();
    assert(submitted == 4001);
    assert(capture_stats.submitted == 4001 && capture_stats.overruns == 1);
    assert(capture_stats.skipped_packets == 360 && capture_stats.retries == 1 &&
           capture_stats.invalid == 1);
    // The invalid block is a restart. The overrun is not: the host opened a
    // new stream before taking another packet from the old one.
    assert(capture_restarts() == 0x10);
    // An overrun counts once the same stream sends again.
    submitted = 0;
    active = 200;
    capture_poll(); // reopen after the invalid block
    active = 203;
    for (unsigned i = 0; i < 40; i++)
        capture_poll();
    assert(submitted == 40);
    active = 207; // a whole ring behind
    capture_poll();
    assert(capture_restarts() == 0x10);
    active = 210;
    for (unsigned i = 0; i < 40; i++)
        capture_poll();
    assert(submitted == 80 && capture_restarts() == 0x11);
    puts("PASS signed PCM20 conversion, ownership, overrun, backpressure and reopen");
}
