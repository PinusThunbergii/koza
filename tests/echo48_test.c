#include "echo48.h"
#include <assert.h>
static struct echo48 p;
static void compare_levels(void) {
    struct stereo b[PCM_BLOCK];
    assert(!echo48_process(&p, 0, b, (enum echo48_mode)3));
    uint64_t energy = 0;
    // One full-scale pulse per ten samples keeps RMS below 128, gain at unity.
    for (unsigned ms = 0; ms < 3000; ms++) {
        for (unsigned i = 0; i < 48; i++) {
            unsigned k = (ms % 250) * 48 + i;
            int16_t x = ms < 1500 ? (k % 10 ? 3 : (k % 20 ? 384 : -384)) : 1000;
            b[i] = (struct stereo){x, x};
        }
        assert(echo48_process(&p, ms, b, ECHO48_COMPARE));
        if (ms >= 1500 && ms % 500 == 0)
            energy = 0;
        for (unsigned i = 0; i < 48; i++) {
            int k = (int)(ms % 500 * 48 + i);
            int y = 0;
            if (ms >= 1500 && k < 12000) {
                int edge = k < 6000 ? k : 11999 - k;
                int v = k % 10 ? 3 : (k % 20 ? 384 : -384);
                if (edge < 480)
                    v = v * edge / 480;
                y = ms < 2000 ? v : ms < 2500 ? v * 3 / 2 : v * 2;
            }
            assert(b[i].left == y && b[i].right == y);
            energy += (unsigned)(y * y);
        }
        if (ms >= 1500)
            assert(p.energy == energy);
    }
    assert(!p.next && p.gain_q8 == 256);
    for (unsigned i = 0; i < 12000; i++)
        assert(!p.samples[i]);
}
int main(void) {
    struct stereo b[PCM_BLOCK] = {0};
    assert(!echo48_process(&p, 1, b, ECHO48_UNITY));
    assert(echo48_gain(0, 0) == 256);
    assert(echo48_gain(49u * 12000, 7) == 256);
    assert(echo48_gain(64u * 12000, 8) == 1536);
    assert(echo48_gain(64u * 64 * 12000, 64) == 512);
    assert(echo48_gain(64u * 64 * 12000, 768) == 128);
    for (unsigned pass = 0; pass < 2; pass++) {
        uint64_t energy = 0;
        for (unsigned ms = 0; ms < 3000; ms++) {
            for (unsigned i = 0; i < 48; i++) {
                int16_t x = ms < 1250 ? 999 : ms >= 1500 ? 777 : (i % 2 ? -32 : 32);
                b[i] = (struct stereo){x, x};
            }
            assert(echo48_process(&p, ms, b, pass ? ECHO48_NORMALIZED : ECHO48_UNITY));
            for (unsigned i = 0; i < 48; i++) {
                int k = (int)(ms % 500 * 48 + i);
                int edge = k < 6000 ? k : 11999 - k;
                int y = ms < 1500 || k >= 12000 ? 0 : (i % 2 ? -32 : 32) * (pass ? 4 : 1);
                if (edge < 480)
                    y = y * edge / 480;
                assert(b[i].left == y && b[i].right == y);
                energy += (unsigned)(y * y);
            }
        }
        assert(p.energy == energy && !p.next);
        for (unsigned i = 0; i < 12000; i++)
            assert(!p.samples[i]);
    }
    compare_levels();
    b[0] = (struct stereo){-1024, -1024};
    assert(!echo48_process(&p, 0, b, ECHO48_UNITY));
    p.samples[11999] = 1;
    echo48_clear(&p);
    assert(!p.samples[11999] && !p.energy && !p.peak && !p.gain_q8 && !p.next);
}
