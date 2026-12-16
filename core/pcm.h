#ifndef KOZA_PCM_H
#define KOZA_PCM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Experimental 48 kHz profile. A frame holds one sample per channel.
enum { PCM_CAPACITY = 96, PCM_BLOCK = 48, PCM_PACKET = 7 };

struct stereo {
    int16_t left;
    int16_t right;
};

struct pcm_queue {
    uint32_t head;
    uint32_t count;
    uint32_t dropped;
    uint32_t silent;
};

// Zero-initialize before use. One foreground owner serializes all four calls.
// Playback and capture packets use signed little-endian PCM16.
struct pcm {
    struct pcm_queue playback;
    struct pcm_queue capture;
    struct stereo speakers[PCM_CAPACITY];
    int16_t mic[PCM_CAPACITY];
};

// Invalid sizes and full queues reject the entire write. The input is borrowed.
bool pcm_receive(struct pcm *pcm, const uint8_t *packet, size_t bytes);
bool pcm_record(struct pcm *pcm, const int16_t *samples, size_t frames);
// Render one codec block. Return the number of real frames before silence.
size_t pcm_render(struct pcm *pcm, struct stereo output[PCM_BLOCK]);
// Fill the entire requested packet, including silence. False means invalid size.
bool pcm_transmit(struct pcm *pcm, uint8_t *packet, size_t bytes);

#endif
