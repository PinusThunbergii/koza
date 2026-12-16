#include "cadence.h"
#include "pcm.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void check_window(void) {
    struct cadence state = {0};
    assert(cadence_next(&state) == 6);
    for (uint32_t measured = 766; measured <= 770; ++measured) {
        assert(cadence_observe(&state, measured));
        uint32_t total = 0;
        for (uint32_t i = 0; i < CADENCE_SLOTS; ++i) {
            uint32_t frames = cadence_next(&state);
            assert(frames >= 5 && frames <= 7);
            total += frames;
        }
        assert(total == measured && state.phase == 0);
    }
    assert(!cadence_observe(&state, 765));
    assert(!cadence_observe(&state, 771));
    assert(!cadence_observe(&state, UINT32_MAX));
    assert(state.window_frames == 770);
}

static bool packet(struct pcm *stream, uint32_t frames) {
    uint8_t wire[PCM_PACKET * 4] = {0};
    return pcm_receive(stream, wire, frames * 4u) && pcm_transmit(stream, wire, frames * 2u) &&
           !stream->capture.silent;
}

static uint32_t run(uint32_t seconds, int32_t ppm, bool adaptive) {
    struct cadence estimate = {0};
    struct pcm stream = {0};
    struct stereo out[PCM_BLOCK];
    int16_t mic[PCM_BLOCK] = {0};
    uint8_t silence[16] = {0};
    for (int i = 0; i < 4; ++i)
        assert(pcm_receive(&stream, silence, sizeof silence));
    assert(pcm_record(&stream, mic, 48) && pcm_record(&stream, mic, 24));

    uint32_t phase = 0, pending = 0, delayed = 0;
    uint32_t counter = UINT32_MAX - 100u, previous = counter;
    uint32_t low = PCM_CAPACITY, high = 0;
    for (uint32_t slot = 1; slot <= seconds * 8000u; ++slot) {
        uint32_t frames = cadence_next(&estimate);
        // Defer one service callback, then deliver both in order.
        if (delayed) {
            if (!packet(&stream, delayed))
                return slot;
            delayed = 0;
        }
        if (slot % 257u == 0 && slot != seconds * 8000u)
            delayed = frames;
        else if (!packet(&stream, frames))
            return slot;
        if (stream.playback.count > high)
            high = stream.playback.count;

        phase += 6u * (uint32_t)(1000000 + ppm);
        uint32_t advanced = phase / 1000000u;
        phase %= 1000000u;
        counter += advanced;
        pending += advanced;
        if (pending >= PCM_BLOCK) {
            if (pcm_render(&stream, out) != PCM_BLOCK || !pcm_record(&stream, mic, PCM_BLOCK))
                return slot;
            pending -= PCM_BLOCK;
        }
        if (stream.playback.count < low)
            low = stream.playback.count;
        assert(stream.playback.count + stream.capture.count == 88u);
        if (adaptive && slot % CADENCE_SLOTS == 0) {
            assert(cadence_observe(&estimate, counter - previous));
            previous = counter;
        }
    }
    assert(!stream.capture.silent && !stream.capture.dropped);
    assert(!stream.playback.silent && !stream.playback.dropped);
    assert(adaptive);
    assert(low >= 6 && high <= 74);
    printf("PASS %u s %+d ppm playback %u..%u frames, capture %u..%u frames\n", seconds, ppm, low,
           high, 88u - high, 88u - low);
    return 0;
}

int main(int argc, char **argv) {
    unsigned long seconds = argc == 2 ? strtoul(argv[1], NULL, 10) : 10;
    if (argc > 2 || !seconds || seconds > 86400)
        return 2;
    check_window();
    const int32_t offsets[] = {100, -100, 1000, -1000};
    for (size_t i = 0; i < sizeof offsets / sizeof offsets[0]; ++i) {
        uint32_t failure = run(10, offsets[i], false);
        assert(failure > 0);
        printf("Fixed rate %+d ppm failed at slot %u\n", offsets[i], failure);
        assert(run((uint32_t)seconds, offsets[i], true) == 0);
        fflush(stdout);
    }
    return 0;
}
