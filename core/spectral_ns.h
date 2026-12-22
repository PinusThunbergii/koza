#ifndef KOZA_SPECTRAL_NS_H
#define KOZA_SPECTRAL_NS_H
// Spectral noise suppression for the recording.
//
// Blocks of SNS_HOP samples go in; each call returns one block, delayed by
// SNS_HOP samples. Frames of 2 * SNS_HOP samples with a square-root Hann
// window and 50 % overlap are padded to RFFT_N and transformed. The noise
// floor of each bin tracks the minimum of the smoothed power and rises
// slowly, faster (about 10 dB/s) once no new minimum came for a second, so a steady
// tone fades to the floor within a few seconds, as steady noise should; the gain is a Wiener gain
// on a decision-directed SNR, never below the floor given at init. Single-precision float, fixed
// storage.
#include "rfft.h"
#include <stdbool.h>
#include <stdint.h>

enum { SNS_HOP = 240, SNS_WINDOW = 2 * SNS_HOP };

struct sns {
    struct rfft fft;
    float window[SNS_HOP];     // first half; the second is its mirror
    float last[SNS_HOP];       // the previous input block
    float overlap[SNS_HOP];    // the second half of the previous output frame
    float smooth[RFFT_BINS];   // smoothed power
    float noise[RFFT_BINS];    // noise power
    float prior[RFFT_BINS];    // G^2 * SNR of the previous frame
    uint16_t since[RFFT_BINS]; // frames since the noise floor last fell
    float frame[RFFT_N];
    float spec[2 * RFFT_BINS];
    int16_t out[SNS_HOP];
    float floor; // lowest gain
    uint32_t frames;
    unsigned step; // 0: idle; else the next step of the block being worked
};

// floor: lowest gain, 0..1; 1 passes the input through unchanged (delayed).
void sns_init(struct sns *s, float floor);
// Forget the signal and the noise, keep the tables.
void sns_reset(struct sns *s);
// in: SNS_HOP samples; out: SNS_HOP samples from SNS_HOP samples earlier.
void sns_block(struct sns *s, const int16_t in[SNS_HOP], int16_t out[SNS_HOP]);
// The same work in SNS_STEPS steps of at most about a sixth of a transform
// each: sns_push takes a block, then sns_step does one step and returns true
// when s->out holds the output block. A push while a block is being worked
// drops that block.
enum { SNS_STEPS = RFFT_FORWARD_PARTS + 4 + RFFT_INVERSE_PARTS + 1 };
void sns_push(struct sns *s, const int16_t in[SNS_HOP]);
bool sns_step(struct sns *s);
#endif
