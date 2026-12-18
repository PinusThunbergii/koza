#include "eq_demo.h"
#include <assert.h>
#include <limits.h>

int main(void) {
    struct eq_demo d = {0};
    struct stereo b[PCM_BLOCK] = {0};
    assert(demo_render(&d, b) == DEMO_FLAT && !d.frames);
    b[PCM_BLOCK - 1].right = 4096;
    assert(demo_render(&d, b) == DEMO_FLAT && d.frames == 1 && b[PCM_BLOCK - 1].right == 2467);
    for (unsigned k = 1; k <= 20001; ++k) {
        for (unsigned i = 0; i < PCM_BLOCK; ++i)
            b[i] = (struct stereo){0, i % 2 ? INT16_MAX : INT16_MIN};
        enum demo_mode mode = demo_render(&d, b);
        assert((unsigned)mode == k / 5000);
        for (unsigned i = 0; i < PCM_BLOCK; ++i) {
            assert(!b[i].left);
            assert(b[i].right >= -DEMO_LIMIT && b[i].right <= DEMO_LIMIT);
            if (k > 20000)
                assert(!b[i].right);
        }
    }
    assert(d.frames == 4 * DEMO_FRAMES);
    return 0;
}
