#include "echo_probe.h"
#include <assert.h>
static struct echo_probe probe;
int main(void) {
    struct stereo b[PCM_BLOCK] = {0};
    assert(!echo_process(&probe, ECHO_HALF, b));
    for (unsigned cycle = 0; cycle < 8; cycle++) {
        int16_t value = cycle % 2 ? -317 : 333;
        uint64_t energy = 0;
        for (unsigned ms = 0; ms < ECHO_PERIOD; ms++) {
            for (unsigned i = 0; i < PCM_BLOCK; i++) {
                int16_t v = ms < ECHO_HALF ? value : 777;
                b[i] = (struct stereo){v, v};
            }
            assert(echo_process(&probe, ms, b));
            for (unsigned i = 0; i < PCM_BLOCK; i++) {
                int pos = (int)(ms % ECHO_HALF) * 48 + (int)i;
                int edge = pos < 36000 ? pos : 71999 - pos;
                int y = ms < ECHO_HALF ? 0 : edge < 480 ? value * (edge / 6) / 80 : value;
                assert(b[i].left == y && b[i].right == y);
                energy += (unsigned)(y * y);
            }
        }
        assert(energy == probe.energy && !probe.next);
        for (unsigned i = 0; i < ECHO_SAMPLES; i++)
            assert(!probe.phrase[i]);
    }
    for (unsigned i = 0; i < PCM_BLOCK; i++)
        b[i] = (struct stereo){0};
    b[0] = (struct stereo){1024, 1024};
    assert(!echo_process(&probe, 0, b));
    b[0] = (struct stereo){42, 42};
    assert(echo_process(&probe, 0, b));
    assert(probe.phrase[0] == 7);
    echo_clear(&probe);
    assert(!probe.energy && !probe.next && !probe.phrase[0]);
}
