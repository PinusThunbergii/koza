#include "monitor.h"
#include "monitor_live.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

// Observe TX samples in playback order across counter wrap. A late
// impulse or stale samples in a reused slot must fail this measurement.
static unsigned impulse_delay(void) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][MONITOR_FRAMES] = {0};
    monitor_sample mic[MONITOR_FRAMES] = {0};
    for (unsigned i = 0; i < 110; i++) {
        uint32_t rx = UINT32_MAX - 100 + i;
        struct stereo *playing = slots[rx % MONITOR_SLOTS];
        for (unsigned j = 0; j < MONITOR_FRAMES; j++) {
            assert(playing[j].left == playing[j].right);
            if (playing[j].left) {
                assert(i >= 100 && j == 7);
                return (i - 100) * MONITOR_FRAMES;
            }
        }
        memset(playing, 0, sizeof slots[0]);
        mic[7] = i == 100 ? 192 : 0;
        assert(monitor_render(&state, rx, rx + 1, mic, slots, true));
        assert(monitor_live_process(&live, slots[(rx + 2) % MONITOR_SLOTS]));
    }
    return 0;
}

static void check_duration(void) {
    struct monitor_live s = {0};
    struct stereo b[MONITOR_FRAMES] = {0};
    for (unsigned n = 0; n < 576000; n += MONITOR_FRAMES)
        assert(monitor_live_process(&s, b));
    assert(!monitor_live_process(&s, b) && s.stop == LIVE_END);
}

// Guard intervals stay in milliseconds regardless of the DMA period.
static void check_guard(bool tone) {
    struct monitor_live s = {0};
    struct stereo b[MONITOR_FRAMES];
    unsigned active = 0;
    for (unsigned n = 0; n < 4800; n += MONITOR_FRAMES) {
        for (unsigned i = 0; i < MONITOR_FRAMES; i++) {
            int16_t x = 0;
            if (n >= 1920) {
                if (tone)
                    x = i % 4 == 1 ? 256 : i % 4 == 3 ? -256 : 0;
                else
                    x = i % 5 < 2 ? 2048 : -2048;
            }
            b[i] = (struct stereo){x, x};
        }
        if (n >= 1920)
            active += MONITOR_FRAMES;
        if (!monitor_live_process(&s, b))
            break;
    }
    assert(s.stop == (tone ? LIVE_TONE : LIVE_LOUD));
    assert(active == (tone ? 24u : 50u) * 48);
    for (unsigned i = 0; i < MONITOR_FRAMES; i++)
        assert(!b[i].left && !b[i].right);
    assert(!monitor_live_process(&s, b));
}

int main(void) {
    unsigned frames = impulse_delay();
    fprintf(stderr, "Impulse offset %u frames\n", frames);
    check_duration();
    check_guard(true);
    check_guard(false);
#ifdef KOZA_MONITOR_HALF
    return frames != 48;
#else
    return frames != 96;
#endif
}
