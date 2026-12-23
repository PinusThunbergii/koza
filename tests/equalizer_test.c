#include "equalizer.h"
#include "check.h"

static void key(struct equalizer *eq, bool down, uint32_t ms) {
    eq_key(eq, down, ms);
    eq_key(eq, down, ms + 20);
}

// 24-bit input of 12000 << 8: DC on the left, the Nyquist tone on the right.
static void response(enum preset preset, uint32_t hz, int dc, int high) {
    struct equalizer eq = {.preset = preset};
    eq_rate(&eq, hz);
    eq_start(&eq);
    struct frame24 b[PCM_BLOCK];
    for (unsigned k = 0; k < 30 * hz / 48000; k++) {
        for (unsigned i = 0; i < PCM_BLOCK; i++)
            b[i] = (struct frame24){12000 << 8, (i % 2 ? 12000 : -12000) * 256};
        eq_render(&eq, b, PCM_BLOCK);
    }
    CHECK(b[47].left / 256 >= dc - 3 && b[47].left / 256 <= dc + 3);
    CHECK(b[47].right / 256 >= high - 150 && b[47].right / 256 <= high + 150);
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
    static const uint32_t rates[] = {44100, 48000, 96000, 192000, 384000};
    for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; r++) {
        response(EQ_FLAT, rates[r], 12000, 12000);
        response(EQ_WARM, rates[r], 12000, 6000);
        response(EQ_CLEAR, rates[r], 4000, 8000);
    }
    // Full-scale swings stay in range and keep their sign through the slews.
    struct frame24 b[PCM_BLOCK];
    eq_rate(&eq, 48000);
    for (unsigned k = 0; k < 120; k++) {
        eq.preset = k < 20 ? EQ_WARM : k < 40 ? EQ_CLEAR : (enum preset)(k % EQ_COUNT);
        for (unsigned i = 0; i < PCM_BLOCK; i++)
            b[i] = (struct frame24){i % 2 ? PCM24_MIN : PCM24_MAX, 0};
        eq_render(&eq, b, PCM_BLOCK);
        CHECK(eq.warm + eq.clear <= 1.0001f && eq.warm >= 0.0f && eq.clear >= 0.0f);
        if (k == 19)
            CHECK(eq.warm > 0.99f);
        if (k == 39)
            CHECK(eq.warm == 0.0f && eq.clear > 0.99f);
        for (unsigned i = 0; i < PCM_BLOCK; i++) {
            CHECK(!b[i].right);
            CHECK(b[i].left >= PCM24_MIN && b[i].left <= PCM24_MAX);
            CHECK(i % 2 ? b[i].left < 0 : b[i].left > 0);
        }
    }
    // 20 ms of slew at any rate.
    eq_rate(&eq, 384000);
    eq.preset = EQ_FLAT;
    eq_start(&eq);
    eq.preset = EQ_WARM;
    for (unsigned k = 0; k < 170; k++)
        eq_render(&eq, b, PCM_BLOCK);
    CHECK(eq.warm == 1.0f);
    eq_start(&eq);
    CHECK(eq.low[0] == 0.0f && eq.low[1] == 0.0f && eq.events == 3);
    return 0;
}
