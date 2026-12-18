// Returning CPU benchmark. Synthetic DAC events, no codec, DMA or USB accesses.
#include "pcm.h"
#include "timer0.h"

enum { BLOCKS = 3000, CHUNK = 6 };
static struct pcm stream;
static struct stereo samples[PCM_BLOCK];
static const uint8_t silence[CHUNK * 4];
static volatile uint32_t *const report = (volatile uint32_t *)0x20007800;
_Static_assert(sizeof(struct stereo) == 4, "PCM16 stereo");

static uint32_t checksum(uint32_t crc) {
    const uint8_t *bytes = (const uint8_t *)samples;
    const size_t byte_count = sizeof samples;
    for (size_t i = 0; i < byte_count; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0u);
    }
    return crc;
}

uint32_t koza_output_probe(void);
__attribute__((section(".entry"))) uint32_t koza_output_probe(void) {
    // All mutable state is zeroed in the transferred image. Call only once.
    uint32_t crc = UINT32_MAX, peak = 0, total = 0;
    uint32_t begin = timer0_sample();
    for (unsigned block = 0; block < BLOCKS; ++block) {
        uint32_t start = timer0_sample();
        for (unsigned i = 0; i < PCM_BLOCK; i += CHUNK)
            if (!pcm_receive(&stream, silence, sizeof silence))
                return 1;
        if (pcm_render(&stream, samples) != PCM_BLOCK)
            return 2;
        uint32_t ticks = start - timer0_sample();
        if (ticks > peak)
            peak = ticks;
        total += ticks;
        crc = checksum(crc);
        if ((block + 1) % 1000 == 0)
            report[block / 1000] = ~crc;
    }
    report[3] = peak;
    report[4] = total;
    report[5] = begin - timer0_sample();
    report[6] = stream.playback.count;
    report[7] = stream.playback.silent | stream.playback.dropped;
    return 0x4b4f5554u;
}
