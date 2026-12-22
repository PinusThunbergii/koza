#include "equalizer.h"
#include "check.h"
#include <limits.h>

static void key(struct equalizer *eq, bool down, uint32_t ms) {
    eq_key(eq, down, ms);
    eq_key(eq, down, ms + 20);
}

static void response(enum preset preset, int dc, int high) {
    struct equalizer eq = {.preset = preset};
    eq_start(&eq);
    struct stereo b[PCM_BLOCK];
    for (unsigned k = 0; k < 30; k++) {
        for (unsigned i = 0; i < PCM_BLOCK; i++)
            b[i] = (struct stereo){12000, i % 2 ? 12000 : -12000};
        eq_render(&eq, b, PCM_BLOCK);
    }
    CHECK(b[47].left >= dc - 2 && b[47].left <= dc + 2);
    CHECK(b[47].right >= high - 2 && b[47].right <= high + 2);
}

int main(void) {
    struct equalizer eq = {0};
    eq_key(&eq, true, 1);
    eq_key(&eq, false, 10);
    key(&eq, true, 50);
    key(&eq, false, 100);
    eq_key(&eq, false, 420);
    CHECK(eq.events == 1 && eq.preset == EQ_WARM);
    key(&eq, true, 500);
    key(&eq, false, 550);
    key(&eq, true, 600);
    key(&eq, false, 650);
    CHECK(eq.events == 2 && eq.preset == EQ_FLAT);
    eq.preset = EQ_CLEAR;
    key(&eq, true, 800);
    eq_key(&eq, true, 1470);
    eq_key(&eq, true, 2500);
    CHECK(eq.events == 3 && eq.preset == EQ_FLAT);
    response(EQ_FLAT, 12000, 12000);
    response(EQ_WARM, 12000, 6095);
    response(EQ_CLEAR, 4000, 7937);
    struct stereo b[PCM_BLOCK];
    for (unsigned k = 0; k < 120; k++) {
        eq.preset = k < 20 ? EQ_WARM : k < 40 ? EQ_CLEAR : (enum preset)(k % EQ_COUNT);
        for (unsigned i = 0; i < PCM_BLOCK; i++)
            b[i] = (struct stereo){i % 2 ? INT16_MIN : INT16_MAX, 0};
        eq_render(&eq, b, PCM_BLOCK);
        CHECK(eq.warm + eq.clear <= 960 && eq.warm >= 0 && eq.clear >= 0);
        if (k == 0)
            CHECK_EQ(eq.warm, 48);
        if (k == 19)
            CHECK_EQ(eq.warm, 960);
        if (k == 39)
            CHECK(eq.warm == 0 && eq.clear == 960);
        for (unsigned i = 0; i < PCM_BLOCK; i++) {
            CHECK(!b[i].right);
            CHECK(i % 2 ? b[i].left < 0 : b[i].left > 0);
        }
    }
    eq_start(&eq);
    CHECK(eq.low[0] == 0 && eq.low[1] == 0 && eq.events == 3);
    return 0;
}
