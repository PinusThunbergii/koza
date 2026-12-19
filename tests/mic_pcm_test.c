#include "../core/mic_pcm.h"
#include <assert.h>
#include <stdio.h>

// The capture conversion before the volume control: bits 4-19 as PCM16.
static int16_t plain(uint32_t word) {
    uint32_t high = (word >> 4) & 0xffffu;
    return (int16_t)((int32_t)(high ^ 0x8000u) - 32768);
}

int main(void) {
    uint32_t x = 12345;
    for (int i = 0; i < 100000; i++) {
        x = x * 1664525u + 1013904223u;
        assert(mic_pcm(x, MIC_PCM_PLAIN) == plain(x));
    }
    assert(mic_pcm(0x7ffff, MIC_PCM_PLAIN) == 32767 && mic_pcm(0x80000, MIC_PCM_PLAIN) == -32768);
    assert(mic_pcm(160, MIC_PCM_TOP) == 100);              // +20 dB: ten times the plain 10
    assert(mic_pcm(0x100000u - 160, MIC_PCM_TOP) == -100); // negative samples
    assert(mic_pcm(0x7ffff, MIC_PCM_TOP) == 32767);        // saturates
    assert(mic_pcm(0x80000, MIC_PCM_TOP) == -32768);
    assert(mic_pcm(0xfff00000u | 160u, MIC_PCM_TOP) == 100);      // upper bits ignored
    assert(mic_pcm(0x7ffff, 0) == 0 && mic_pcm(0x80000, 0) == 0); // mute
    assert(mic_pcm_gain(32768) == MIC_PCM_TOP);
    assert(mic_pcm_gain(3277) == 4096); // -20 dB of the host scale is the plain conversion
    assert(mic_pcm_gain(0) == 0 && mic_pcm_gain(40000) == MIC_PCM_TOP);
    puts("PASS mic_pcm keeps the plain conversion at 4096, scales and saturates");
    return 0;
}
