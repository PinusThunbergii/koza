#include "noise_gate.h"
#include "check.h"
#include <math.h>
#include <stdio.h>

enum { BLOCK = 240, PACKET = 48 };
static unsigned seed = 1;
static int16_t noise(int amplitude) {
    seed = seed * 1103515245u + 12345u;
    return (int16_t)((int)(seed >> 16 & 0x7fff) % (2 * amplitude + 1) - amplitude);
}

static struct noise_gate g;
// Run blocks of noise (and a tone of the given amplitude), return the last
// packet's gain.
static unsigned t;
static uint32_t run(unsigned blocks, int noise_level, double tone) {
    int16_t pcm[BLOCK];
    uint32_t gain = 0;
    for (unsigned b = 0; b < blocks; b++) {
        for (unsigned i = 0; i < BLOCK; i++, t++)
            pcm[i] = (int16_t)(noise(noise_level) + tone * sin(6.283 * 300.0 * t / 48000.0));
        const uint32_t level = noise_gate_measure(pcm, BLOCK);
        noise_gate_block(&g, level, level);
        for (unsigned p = 0; p < BLOCK / PACKET; p++)
            gain = noise_gate_step(&g);
    }
    return gain;
}

int main(void) {
    int16_t flat[4] = {-3, 3, -3, 3};
    CHECK(noise_gate_measure(flat, 4) == 3 && noise_gate_measure(flat, 0) == 0);
    // Unity before any block.
    CHECK_EQ(noise_gate_step(&g), NOISE_GATE_UNITY);
    // Steady noise: the gate closes to the depth within a second.
    CHECK_EQ(run(200, 300, 0), NOISE_GATE_DEPTH);
    // Speech-like tone well above the noise: open at once (within 2 blocks).
    CHECK(run(2, 300, 3000) > NOISE_GATE_UNITY * 95 / 100);
    // Speech, 300 ms of voice and 100 ms of pause, for 5 s: open throughout,
    // the pauses included.
    for (unsigned word = 0; word < 12; word++) {
        CHECK(run(60, 300, 3000) > NOISE_GATE_UNITY * 95 / 100);
        CHECK(run(20, 300, 0) > NOISE_GATE_UNITY * 95 / 100);
    }
    (void)run(60, 300, 3000);
    // After it ends: open for the hold, then closed within another 100 ms.
    CHECK(run(NOISE_GATE_HOLD - 2, 300, 0) > NOISE_GATE_UNITY * 95 / 100);
    CHECK_EQ(run(30, 300, 0), NOISE_GATE_DEPTH);
    // A louder room: the floor follows within a few seconds and the gate
    // closes again.
    (void)run(200, 900, 0);
    CHECK_EQ(run(1200, 900, 0), NOISE_GATE_DEPTH);
    // A voice over the louder room opens it.
    CHECK(run(4, 900, 3600) > NOISE_GATE_UNITY * 95 / 100);
    // Closing steps are small: no packet loses more than 0.25 dB.
    (void)run(NOISE_GATE_HOLD, 900, 0);
    uint32_t before = noise_gate_step(&g);
    for (unsigned p = 0; p < 200; p++) {
        const uint32_t now = noise_gate_step(&g);
        CHECK(now <= before && now * 1000u >= before * 971u);
        before = now;
    }
    puts("PASS noise gate: closes on steady noise, opens on speech at once, holds, follows a "
         "louder room");
    return 0;
}
