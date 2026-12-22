#ifndef KOZA_NOISE_GATE_H
#define KOZA_NOISE_GATE_H
// Noise reduction on the recording: a downward gate that follows the noise
// floor. Each 5 ms block is measured (mean absolute value) before it is sent;
// the floor falls to a quieter block at once and rises by about 3.4 dB
// a second, so it settles on the pauses between words. A block NOISE_GATE_OPEN times above the
// floor opens the gate; it stays open NOISE_GATE_HOLD blocks after the last such block, then closes
// to NOISE_GATE_DEPTH, about 1 dB per block. The gain moves once per 1 ms
// packet, so the steps are small. Gains are q15 (32768 = 0 dB).
#include <stdbool.h>
#include <stdint.h>

enum {
    NOISE_GATE_UNITY = 32768,
    NOISE_GATE_DEPTH = 8231, // -12 dB
    NOISE_GATE_OPEN = 3,     // x3 (+9.5 dB) over the floor is speech
    NOISE_GATE_PEAK = 6,     // or one block x6 (+15.6 dB), for an early open
    NOISE_GATE_HOLD = 40,    // blocks (200 ms)
    NOISE_GATE_FLOOR_MIN = 2,
};

struct noise_gate {
    uint32_t floor;   // noise level in the block measure's units, q8
    uint32_t gain;    // q15, now
    uint32_t last[2]; // the two blocks before
    uint16_t hold;    // blocks left open
    bool primed;
};

// The measure of one block: mean absolute value of PCM16 samples.
uint32_t noise_gate_measure(const int16_t *pcm, unsigned n);
// A new block with this measure (and the next block's, for an early open;
// pass the same value if it is not complete yet).
void noise_gate_block(struct noise_gate *g, uint32_t level, uint32_t next);
// The gain for the next packet.
uint32_t noise_gate_step(struct noise_gate *g);
#endif
