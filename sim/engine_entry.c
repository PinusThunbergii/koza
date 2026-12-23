// Test entry points for sim/engine.py. Not part of any T1 image.
#include "engine.h"
#include <stddef.h>

static struct engine_config config = {.adc_cfg = 0x187f, .mic_gain = 409, .dac_gain = 0xfffef};

unsigned sim_start(unsigned adc_cfg) {
    if (adc_cfg)
        config.adc_cfg = adc_cfg;
    return engine_start(&config) ? 0 : engine_status();
}

unsigned sim_adc_cfg(void) {
    return engine_adc_cfg();
}

unsigned sim_poll(void) {
    engine_poll();
    return engine_status();
}

void sim_play(const struct frame24 *frames, unsigned count) {
    engine_play(frames, count);
}

unsigned sim_stop(void) {
    engine_stop();
    return engine_status();
}

void sim_stats(struct engine_stats *out) {
    engine_stats(out);
}

void *memcpy(void *d, const void *s, size_t n) {
    unsigned char *o = d;
    const unsigned char *i = s;
    while (n--)
        *o++ = *i++;
    return d;
}

void *memset(void *p, int v, size_t n) {
    unsigned char *c = p;
    while (n--)
        *c++ = (unsigned char)v;
    return p;
}
