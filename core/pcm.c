#include "pcm.h"

static int16_t decode(const uint8_t *bytes) {
    int32_t value = bytes[0] + 256 * bytes[1];
    return (int16_t)(value < 32768 ? value : value - 65536);
}

static bool room(struct pcm_queue *queue, uint32_t frames) {
    if (frames > PCM_CAPACITY - queue->count) {
        queue->dropped += frames;
        return false;
    }
    return true;
}

static uint32_t append(struct pcm_queue *queue) {
    uint32_t index = (queue->head + queue->count) % PCM_CAPACITY;
    ++queue->count;
    return index;
}

static uint32_t consume(struct pcm_queue *queue) {
    uint32_t index = queue->head;
    queue->head = (index + 1u) % PCM_CAPACITY;
    --queue->count;
    return index;
}

bool pcm_receive(struct pcm *pcm, const uint8_t *packet, size_t bytes) {
    if (!bytes || bytes % 4u || bytes > PCM_PACKET * 4u ||
        !room(&pcm->playback, (uint32_t)(bytes / 4u)))
        return false;
    for (size_t i = 0; i < bytes; i += 4u) {
        pcm->speakers[append(&pcm->playback)] =
            (struct stereo){decode(packet + i), decode(packet + i + 2)};
    }
    return true;
}

size_t pcm_render(struct pcm *pcm, struct stereo output[PCM_BLOCK]) {
    uint32_t real = pcm->playback.count < PCM_BLOCK ? pcm->playback.count : PCM_BLOCK;
    for (uint32_t i = 0; i < real; ++i)
        output[i] = pcm->speakers[consume(&pcm->playback)];
    for (uint32_t i = real; i < PCM_BLOCK; ++i)
        output[i] = (struct stereo){0, 0};
    pcm->playback.silent += PCM_BLOCK - real;
    return real;
}

bool pcm_record(struct pcm *pcm, const int16_t *samples, size_t frames) {
    if (!frames || frames > PCM_BLOCK || !room(&pcm->capture, (uint32_t)frames))
        return false;
    for (size_t i = 0; i < frames; ++i)
        pcm->mic[append(&pcm->capture)] = samples[i];
    return true;
}

bool pcm_transmit(struct pcm *pcm, uint8_t *packet, size_t bytes) {
    if (!bytes || bytes % 2u || bytes > PCM_PACKET * 2u)
        return false;
    for (size_t i = 0; i < bytes; i += 2u) {
        uint16_t sample = 0;
        if (pcm->capture.count)
            sample = (uint16_t)pcm->mic[consume(&pcm->capture)];
        else
            ++pcm->capture.silent;
        packet[i] = (uint8_t)sample;
        packet[i + 1] = (uint8_t)(sample >> 8);
    }
    return true;
}
