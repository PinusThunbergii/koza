#include "monitor_live.h"
#include <assert.h>
#include <math.h>
#include <string.h>

static void tone(struct stereo b[PCM_BLOCK], unsigned ms, unsigned hz, int amplitude) {
    for (unsigned i = 0; i < PCM_BLOCK; i++) {
        int16_t x =
            (int16_t)lround(amplitude * sin(6.283185307179586 * hz * (ms * PCM_BLOCK + i) / 48000));
        b[i] = (struct stereo){x, x};
    }
}
static void check_mute(struct monitor_live *s, struct stereo b[PCM_BLOCK], enum live_stop reason) {
    assert(s->stop == reason);
    for (unsigned pass = 0; pass < 2; pass++) {
        for (unsigned i = 0; i < PCM_BLOCK; i++)
            assert(!b[i].left && !b[i].right);
        tone(b, 0, 200, 20);
        assert(!monitor_live_process(s, b) && s->stop == reason);
    }
}
int main(void) {
    struct stereo b[PCM_BLOCK], ref[PCM_BLOCK];
    struct monitor_live s = {0};
    struct monitor_level predictor = {0};
    for (unsigned ms = 0; ms < LIVE_MS; ms++) {
        tone(b, ms, 180, 24);
        memcpy(ref, b, sizeof b);
        assert(monitor_level_predict(&predictor, ref));
        assert(monitor_live_process(&s, b));
        unsigned energy = 0;
        for (unsigned i = 0; i < PCM_BLOCK; i++) {
            int y = b[i].left;
            assert(y == b[i].right && y >= -LIVE_PEAK && y <= LIVE_PEAK);
            if (ms >= 20 && ms < LIVE_MS - 20)
                assert(2 * y == ref[i].left);
            energy += (unsigned)(y * y);
        }
        assert(energy <= LIVE_RMS * LIVE_RMS * PCM_BLOCK);
        if (!ms)
            assert(!b[0].left);
    }
    assert(!b[PCM_BLOCK - 1].left);
    assert(!monitor_live_process(&s, b));
    check_mute(&s, b, LIVE_END);
    const unsigned frequencies[] = {1500, 2317, 4500, 7980, 12000};
    for (unsigned f = 0; f < sizeof frequencies / sizeof frequencies[0]; f++) {
        s = (struct monitor_live){0};
        for (unsigned ms = 0; ms < 150; ms++) {
            tone(b, ms, frequencies[f], 32);
            if (!monitor_live_process(&s, b))
                break;
        }
        check_mute(&s, b, LIVE_TONE);
    }
    s = (struct monitor_live){0};
    for (unsigned ms = 0; ms < 150; ms++) {
        for (unsigned i = 0; i < PCM_BLOCK; i++) {
            int16_t v = i % 5 < 2 ? 128 : -128;
            b[i] = (struct stereo){v, v};
        }
        if (!monitor_live_process(&s, b))
            break;
    }
    check_mute(&s, b, LIVE_LOUD);
    s = (struct monitor_live){0};
    tone(b, 0, 200, 20);
    b[47] = (struct stereo){1024, 1024};
    assert(!monitor_live_process(&s, b));
    check_mute(&s, b, LIVE_INPUT);
}
