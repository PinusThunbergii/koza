// Simulation and RAM benchmark only. Substitute a deterministic source at the PCM queue boundary.
#include "dac.h"

bool sim_receive(struct pcm *stream, const uint8_t *data,
                 size_t bytes) __asm__("__wrap_pcm_receive");
bool real_receive(struct pcm *stream, const uint8_t *data,
                  size_t bytes) __asm__("__real_pcm_receive");
size_t sim_render(struct pcm *stream, struct stereo *block) __asm__("__wrap_pcm_render");
size_t real_render(struct pcm *stream, struct stereo *block) __asm__("__real_pcm_render");

static int16_t sine(unsigned phase) {
    static const int16_t quarter[] = {0,     4277,  8481,  12539, 16383, 19947, 23170,
                                      25996, 28377, 30273, 31650, 32487, 32767};
    unsigned x = phase % 24u;
    int16_t value = quarter[x <= 12 ? x : 24 - x];
    return phase % 48u < 24 ? value : (int16_t)-value;
}

bool sim_receive(struct pcm *stream, const uint8_t *data, size_t bytes) {
    static unsigned frames;
    struct stereo input[PCM_PACKET];
    if (!data || !bytes || bytes % 4 || bytes > sizeof input)
        return false;
    for (size_t i = 0; i < bytes / 4; ++i) {
        unsigned ms = frames / PCM_BLOCK;
        input[i].left = (ms < 1000 || ms >= 2000) ? sine(frames) : 0;
        input[i].right = ms >= 1000 ? sine(2 * frames) : 0;
        ++frames;
    }
    return real_receive(stream, (const uint8_t *)input, bytes);
}

size_t sim_render(struct pcm *stream, struct stereo *block) {
    static struct dac state;
    static unsigned blocks;
    // Synthetic acknowledgements only. No T1 power or mute writes.
    switch (blocks) {
    case 0:
        dac_event_apply(&state, DAC_APPROVED);
        break;
    case 1:
        dac_event_apply(&state, DAC_MUTED);
        break;
    case 100:
        dac_event_apply(&state, DAC_STABLE_WITH_SILENCE);
        break;
    case 200:
        dac_event_apply(&state, DAC_UNMUTED);
        break;
    case 2780:
        dac_event_apply(&state, DAC_STOP);
        break;
    case 2850:
        dac_event_apply(&state, DAC_DRAINED);
        break;
    case 2851:
        dac_event_apply(&state, DAC_MUTED);
        break;
    case 2900:
        dac_event_apply(&state, DAC_POWERED_DOWN);
        break;
    }
    unsigned ms = blocks++ % 1000;
    size_t got = real_render(stream, block);
    unsigned target = ms >= 200 && ms < 780 ? 256u : 0u;
    if (!dac_render(&state, block, got, target))
        return 0;
    return got;
}
