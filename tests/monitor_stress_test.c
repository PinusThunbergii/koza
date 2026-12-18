#include "monitor.h"
#include "monitor_live.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

// Exercise equivalent input across block sizes. No recording or audio device.
struct stimulus {
    uint32_t seed;
    uint32_t phase;
    uint32_t increment;
    int level;
};

static int32_t sample(struct stimulus *s, unsigned frame) {
    s->seed = s->seed * 1664525u + 1013904223u;
    if (frame % 4800 == 0) {
        // Change the fundamental and envelope every 100 ms.
        unsigned hz = 85 + s->seed % 286;
        s->increment = (uint32_t)(((uint64_t)hz << 32) / 48000);
        s->level = 60 + (int)((s->seed >> 16) % 900);
    }
    s->phase += s->increment;
    int triangle = (int)(s->phase >> 20) - 2048;
    int x = ((triangle < 0 ? -triangle : triangle) - 1024) * s->level / 1024;
    // A mix of rests, bursts, weak speech-like envelopes and rare impulses.
    unsigned at = frame % 48000;
    if (at < 7200 || at >= 43200)
        x = 0;
    else if (at < 19200)
        x /= 4;
    if (at == 28800)
        x = (frame / 48000) % 2 ? -16000 : 16000;
    return x + (int)(s->seed >> 28) - 8 + 600;
}

struct stats {
    uint64_t input_energy, output_energy, frames;
    unsigned peak;
};

static void trial(struct stimulus *source, struct stats *stats, unsigned run) {
    struct monitor state = {0};
    struct monitor_live live = {0};
    struct stereo slots[MONITOR_SLOTS][MONITOR_FRAMES] = {0};
    monitor_sample mic[MONITOR_FRAMES];
    uint32_t origin = UINT32_MAX - (run * 197u + 7u) % LIVE_BLOCKS;
    uint64_t previous = stats->output_energy;
    for (unsigned block = 0; block < LIVE_BLOCKS; block++) {
        uint32_t rx = origin + block;
        unsigned target = (rx + 2) % MONITOR_SLOTS;
        struct stereo *b = slots[target];
        for (unsigned j = 0; j < MONITOR_FRAMES; j++) {
            int32_t x = sample(source, block * MONITOR_FRAMES + j);
            stats->input_energy += (uint64_t)((int64_t)x * x);
            mic[j] = x;
            b[j] = (struct stereo){INT16_MAX, INT16_MIN};
        }
        assert(monitor_render(&state, rx, rx + 1, mic, slots, true));
        assert(monitor_live_process(&live, b));
        unsigned energy = 0;
        for (unsigned j = 0; j < MONITOR_FRAMES; j++) {
            int x = b[j].left;
            assert(x == b[j].right);
            if ((!block && !j) || (block == LIVE_BLOCKS - 1 && j == MONITOR_FRAMES - 1))
                assert(!x);
            unsigned magnitude = (unsigned)(x < 0 ? -x : x);
            if (magnitude > stats->peak)
                stats->peak = magnitude;
            assert(magnitude <= 6912);
            energy += (unsigned)(x * x);
        }
        assert(energy <= 2304u * 2304 * MONITOR_FRAMES);
        stats->output_energy += energy;
        stats->frames += MONITOR_FRAMES;
    }
    assert(stats->output_energy > previous);
    for (unsigned pass = 0; pass < 2; pass++) {
        memset(slots[0], 1, sizeof slots[0]);
        assert(!monitor_live_process(&live, slots[0]) && live.stop == LIVE_END);
        for (unsigned j = 0; j < MONITOR_FRAMES; j++)
            assert(!slots[0][j].left && !slots[0][j].right);
    }
    uint32_t next = state.next;
    assert(!monitor_render(&state, next, next + 2, mic, slots, true));
    assert(!monitor_render(&state, next, next + 1, mic, slots, true));
}

int main(int argc, char **argv) {
    if (argc != 1 && (argc != 2 || strcmp(argv[1], "--three-hours")))
        return 2;
    unsigned trials = argc == 1 ? 1 : 900;
    struct stimulus source = {.seed = 17};
    struct stats stats = {0};
    for (unsigned run = 0; run < trials; run++)
        trial(&source, &stats, run);
    assert(stats.frames == UINT64_C(576000) * trials);
    printf("block=%u trials=%u frames=%" PRIu64 " input=%" PRIu64 " output=%" PRIu64 " peak=%u\n",
           (unsigned)MONITOR_FRAMES, trials, stats.frames, stats.input_energy, stats.output_energy,
           stats.peak);
}
