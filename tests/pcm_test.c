#include "pcm.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void failures(void) {
    struct pcm stream = {0};
    uint8_t wire[PCM_PACKET * 4] = {0, 128, 255, 127, 255, 255, 0, 0};
    int16_t mic[PCM_BLOCK] = {INT16_MIN, INT16_MAX, -1, 0};
    struct stereo out[PCM_BLOCK];
    assert(!pcm_receive(&stream, wire, 0));
    assert(!pcm_receive(&stream, wire, 3));
    assert(!pcm_receive(&stream, wire, SIZE_MAX - 3u));
    assert(!pcm_record(&stream, mic, SIZE_MAX));
    assert(!pcm_transmit(&stream, wire, 1));
    assert(!pcm_transmit(&stream, wire, 16));
    assert(stream.playback.count == 0 && stream.playback.dropped == 0 &&
           stream.capture.silent == 0);
    assert(pcm_receive(&stream, wire, 8));
    assert(pcm_render(&stream, out) == 2);
    assert(out[0].left == INT16_MIN && out[0].right == INT16_MAX && out[1].left == -1 &&
           out[1].right == 0);
    for (size_t i = 2; i < PCM_BLOCK; ++i)
        assert(!out[i].left && !out[i].right);
    assert(stream.playback.silent == 46);
    assert(pcm_record(&stream, mic, 4));
    uint8_t back[12];
    assert(pcm_transmit(&stream, back, sizeof back));
    for (size_t i = 0; i < sizeof back; ++i)
        assert(back[i] == wire[i]);
    assert(stream.capture.silent == 2);
    for (int i = 0; i < 16; ++i)
        assert(pcm_receive(&stream, wire, 24));
    assert(!pcm_receive(&stream, wire, 8));
    assert(stream.playback.count == 96 && stream.playback.dropped == 2);
    assert(pcm_record(&stream, mic, 48) && pcm_record(&stream, mic, 48));
    assert(!pcm_record(&stream, mic, 1));
    assert(stream.capture.count == 96 && stream.capture.dropped == 1);
    assert(pcm_render(&stream, out) == 48 && out[0].left == INT16_MIN);
    assert(pcm_transmit(&stream, back, 8));
    for (size_t i = 0; i < 8; ++i)
        assert(back[i] == wire[i]);
}

// Independent counters produce recognizable left, right and microphone sequences.
static void duplex(uint32_t blocks) {
    struct pcm stream = {0};
    uint32_t sample = 0;
    for (uint32_t block = 0; block < blocks; ++block) {
        int16_t mic[PCM_BLOCK];
        struct stereo out[PCM_BLOCK];
        for (uint32_t i = 0; i < PCM_BLOCK; ++i)
            mic[i] = (int16_t)((int32_t)((sample + i + 19u) & 65535u) - 32768);
        assert(pcm_record(&stream, mic, PCM_BLOCK));
        uint32_t sent = 0;
        for (uint32_t slot = 0; slot < 8; ++slot) {
            uint8_t wire[PCM_PACKET * 4], back[PCM_PACKET * 2];
            // Every adjacent pair carries twelve frames in total.
            uint32_t first = 5u + (block + slot / 2u) % 3u;
            uint32_t frames = slot % 2u ? 12u - first : first;
            for (uint32_t i = 0; i < frames; ++i) {
                uint32_t seq = sample + sent + i;
                wire[4 * i] = (uint8_t)seq;
                wire[4 * i + 1] = (uint8_t)(seq >> 8);
                wire[4 * i + 2] = (uint8_t)~seq;
                wire[4 * i + 3] = (uint8_t)(~seq >> 8);
            }
            assert(pcm_receive(&stream, wire, frames * 4u));
            assert(pcm_transmit(&stream, back, frames * 2u));
            for (uint32_t i = 0; i < frames; ++i) {
                uint16_t expected = (uint16_t)mic[sent + i];
                assert(back[2 * i] == (uint8_t)expected && back[2 * i + 1] == expected >> 8);
            }
            sent += frames;
        }
        assert(sent == PCM_BLOCK && pcm_render(&stream, out) == PCM_BLOCK);
        for (uint32_t i = 0; i < PCM_BLOCK; ++i) {
            assert((uint16_t)out[i].left == (uint16_t)(sample + i));
            assert((uint16_t)out[i].right == (uint16_t)~(sample + i));
        }
        assert(!stream.playback.count && !stream.capture.count);
        sample += PCM_BLOCK;
    }
    assert(!stream.playback.dropped && !stream.playback.silent);
    assert(!stream.capture.dropped && !stream.capture.silent);
}

// One extra or missing frame per 10,000 nominal frames. No feedback.
// Mirror the T1 two-slot fixture with distinct nonzero samples on the host.
static void refill(void) {
    struct pcm stream = {0};
    struct stereo slots[2][PCM_BLOCK] = {0};
    for (unsigned block = 0; block < 16; block++) {
        unsigned packets = block == 8 ? 7 : 8;
        for (unsigned packet = 0; packet < packets; packet++) {
            uint8_t wire[24];
            for (unsigned frame = 0; frame < 6; frame++) {
                uint16_t left = (uint16_t)(1 + block * 48 + packet * 6 + frame);
                uint16_t right = (uint16_t)(0u - left);
                wire[4 * frame] = (uint8_t)left;
                wire[4 * frame + 1] = (uint8_t)(left >> 8);
                wire[4 * frame + 2] = (uint8_t)right;
                wire[4 * frame + 3] = (uint8_t)(right >> 8);
            }
            assert(pcm_receive(&stream, wire, sizeof wire));
        }
        struct stereo *out = slots[block & 1u];
        assert(pcm_render(&stream, out) == packets * 6);
        for (unsigned frame = 0; frame < PCM_BLOCK; frame++) {
            int expected = frame < packets * 6 ? (int)(1 + block * 48 + frame) : 0;
            assert(out[frame].left == expected && out[frame].right == -expected);
        }
        assert(stream.playback.count == 0);
    }
    assert(stream.playback.head == 90 && stream.playback.silent == 6 && !stream.playback.dropped);
}

static void drift(bool fast) {
    struct pcm stream = {0};
    uint8_t wire[PCM_PACKET * 4] = {0};
    int16_t mic[PCM_BLOCK] = {0};
    struct stereo out[PCM_BLOCK];
    assert(pcm_record(&stream, mic, 24));
    for (int i = 0; i < 4; ++i)
        assert(pcm_receive(&stream, wire, 24));
    uint32_t phase = 0;
    for (uint32_t block = 1; block <= 5210; ++block) {
        phase += PCM_BLOCK;
        bool slip = phase >= 10000;
        if (slip)
            phase -= 10000;
        bool recorded = pcm_record(&stream, mic, PCM_BLOCK);
        assert(recorded == (fast || block != 5210));
        for (uint32_t slot = 0; slot < 8; ++slot) {
            uint32_t frames = slip && slot == 7 ? (fast ? 7u : 5u) : 6u;
            bool received = pcm_receive(&stream, wire, frames * 4u);
            assert(received == !(fast && block == 5209 && slot == 7));
            assert(pcm_transmit(&stream, wire, frames * 2u));
        }
        size_t rendered = pcm_render(&stream, out);
        assert(rendered == (!fast && block == 5209 ? 47u : 48u));
        if (block <= 5208) {
            uint32_t correction = block * PCM_BLOCK / 10000u;
            assert(stream.playback.count == (fast ? 24u + correction : 24u - correction));
            assert(stream.capture.count == (fast ? 24u - correction : 24u + correction));
            assert(stream.capture.silent == 0);
        }
    }
    assert(stream.playback.dropped == (fast ? 7u : 0u));
    assert(stream.playback.silent == (fast ? 0u : 1u));
    assert(stream.capture.dropped == (fast ? 0u : 48u));
    assert(stream.capture.silent == (fast ? 1u : 0u));
}

int main(int argc, char **argv) {
    unsigned long seconds = argc == 2 ? strtoul(argv[1], NULL, 10) : 2;
    if (argc > 2 || !seconds || seconds > 86400)
        return 2;
    failures();
    refill();
    drift(true);
    drift(false);
    duplex((uint32_t)seconds * 1000u);
    printf("PASS %lu simulated seconds, %lu frames each way\n", seconds, seconds * 48000ul);
    return 0;
}
