#include "noise_gate.h"

uint32_t noise_gate_measure(const int16_t *pcm, unsigned n) {
    uint32_t sum = 0;
    for (unsigned i = 0; i < n; i++) {
        const int32_t v = pcm[i];
        sum += (uint32_t)(v < 0 ? -v : v);
    }
    return n ? sum / n : 0;
}

void noise_gate_block(struct noise_gate *g, uint32_t level, uint32_t next) {
    if (!g->primed) {
        g->primed = true;
        g->floor = (level > NOISE_GATE_FLOOR_MIN ? level : NOISE_GATE_FLOOR_MIN) * 256u;
        g->gain = NOISE_GATE_UNITY;
        g->hold = NOISE_GATE_HOLD;
        g->last[0] = g->last[1] = level;
    }
    // 20 ms around this block, one period of 50 Hz hum: two blocks before,
    // this one and the next.
    const uint32_t window = (g->last[0] + g->last[1] + level + next) / 4u;
    g->last[0] = g->last[1];
    g->last[1] = level;
    const uint32_t peak = next > level ? next : level;
    if (window * 256u > g->floor * NOISE_GATE_OPEN || peak * 256u > g->floor * NOISE_GATE_PEAK)
        g->hold = NOISE_GATE_HOLD;
    else if (g->hold)
        --g->hold;
    // The floor, q8: down by 1/16 of the gap per block, up by 1/512 per
    // block (about 3.4 dB a second at 200 blocks a second). It settles near
    // the quietest twentieth of the windows, not on a single quiet block.
    if (window * 256u < g->floor)
        g->floor -= (g->floor - window * 256u) / 16u;
    else
        g->floor += g->floor / 512u + 1u;
    if (g->floor < NOISE_GATE_FLOOR_MIN * 256u)
        g->floor = NOISE_GATE_FLOOR_MIN * 256u;
}

uint32_t noise_gate_step(struct noise_gate *g) {
    if (!g->primed)
        return NOISE_GATE_UNITY;
    if (g->hold) {
        g->gain += (NOISE_GATE_UNITY - g->gain + 1u) / 2u; // open within a few packets
    } else if (g->gain > NOISE_GATE_DEPTH) {
        // About -0.2 dB per packet, -1 dB per block.
        const uint32_t down = g->gain - g->gain * 125u / 128u;
        g->gain = g->gain - down < NOISE_GATE_DEPTH ? NOISE_GATE_DEPTH : g->gain - down;
    }
    return g->gain;
}
