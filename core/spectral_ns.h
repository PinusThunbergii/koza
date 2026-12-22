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
    float floor; // lowest gain
    uint32_t frames;
};

// floor: lowest gain, 0..1; 1 passes the input through unchanged (delayed).
void sns_init(struct sns *s, float floor);
// Forget the signal and the noise, keep the tables.
void sns_reset(struct sns *s);
// in: SNS_HOP samples; out: SNS_HOP samples from SNS_HOP samples earlier.
void sns_block(struct sns *s, const int16_t in[SNS_HOP], int16_t out[SNS_HOP]);
#endif
