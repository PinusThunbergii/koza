#include "capture.h"
#include "capture_rate.h"
#include "capture_stats.h"
#include <assert.h>
#include <stdio.h>

static uint32_t slots[CAPTURE_SLOTS][CAPTURE_WORDS];
static uint32_t id, active, packets;
static int32_t previous;
static bool ready;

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
    assert(slot < CAPTURE_SLOTS && slot != active % CAPTURE_SLOTS);
    return slots[slot];
}
bool capture_submit(const int16_t pcm[48]) {
    assert(ready);
    for (unsigned i = 0; i < 48; i++) {
        int32_t step = pcm[i] - previous;
        if (packets || i)
            assert(step >= -5 && step <= 5);
        previous = pcm[i];
    }
    ++packets;
    return true;
}

static void trial(unsigned hz) {
    ++id;
    capture_stats_reset(id);
    packets = 0;
    unsigned completed = 0;
    for (unsigned ms = 0; ms < 60000; ms++) {
        active = (uint32_t)(((uint64_t)ms * hz) / (1000 * CAPTURE_WORDS));
        while (completed < active) {
            for (unsigned j = 0; j < CAPTURE_WORDS; j++) {
                unsigned t = (completed * CAPTURE_WORDS + j) % 8192;
                int32_t value = (int32_t)(t < 4096 ? t : 8192 - t) * 4 - 8192;
                slots[completed % CAPTURE_SLOTS][j] = (uint32_t)(value * 16) & 0xfffffu;
            }
            ++completed;
        }
        ready = false;
        capture_poll();
        ready = true;
        unsigned before = packets;
        capture_poll();
        if (before)
            assert(packets == before + 1);
    }
    assert(packets > 59850 && !capture_stats.overruns && !capture_stats.skipped_packets);
    printf("PASS capture %u Hz to 48000 Hz, %u packets\n", hz, packets);
}

int main(void) {
    struct capture_rate rate = {.step = CAPTURE_ONE};
    int16_t pcm[CAPTURE_PACKET];
    active = 2;
    slots[0][0] = 0x80000;
    slots[0][1] = 0x7ffff;
    slots[0][2] = 0xfffff;
    assert(capture_interpolate(&rate, active, 0, pcm));
    assert(pcm[0] == -32768 && pcm[1] == 32767 && pcm[2] == -1);
    rate.phase = CAPTURE_LIMIT - CAPTURE_ONE / 2;
    slots[0][CAPTURE_WORDS - 1] = 0x80000;
    slots[1][0] = 0x7ffff;
    assert(!capture_interpolate(&rate, 1, 0, pcm));
    assert(capture_interpolate(&rate, active, 0, pcm) && pcm[0] == -1);
    trial(46000);
    trial(46848);
    trial(46875);
    trial(48000);
    trial(48500);
}
