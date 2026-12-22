#ifndef KOZA_RFFT_H
#define KOZA_RFFT_H
// Real FFT of 512 samples through a radix-4 complex FFT of 256 points: the
// even samples are the real parts, the odd ones the imaginary parts, and a
// final pass splits the result into the 257 bins of the real signal.
// Twiddles are laid out per stage in the order the loops read them. The
// forward transform is unscaled; the inverse divides by 512, so that
// inverse(forward(x)) == x. Single-precision float, no allocation.
enum { RFFT_N = 512, RFFT_BINS = RFFT_N / 2 + 1, RFFT_FORWARD_PARTS = 5, RFFT_INVERSE_PARTS = 6 };

struct rfft {
    float stage[2 * 3 * 85]; // W, W^2, W^3 for k < L/4 of stages L = 256, 64, 16
    float split[2 * 128];    // e^(-2 pi i k / 512), k < 128
};

// Fill the tables once.
void rfft_init(struct rfft *t);
// x: 512 samples, used as work space and destroyed. spec: bins 0..256 as
// re, im pairs (spec[1] and spec[2 * 256 + 1] are 0).
void rfft_forward(const struct rfft *t, float x[RFFT_N], float spec[2 * RFFT_BINS]);
// spec: 257 bins (re, im), destroyed; x: 512 samples.
void rfft_inverse(const struct rfft *t, float spec[2 * RFFT_BINS], float x[RFFT_N]);
// The same transforms in parts of about a fifth each, for callers that must
// not hold the core for a whole transform: parts 0 .. RFFT_FORWARD_PARTS - 1
// (or RFFT_INVERSE_PARTS - 1) in order, with the same arrays.
void rfft_forward_part(const struct rfft *t, unsigned part, float x[RFFT_N],
                       float spec[2 * RFFT_BINS]);
void rfft_inverse_part(const struct rfft *t, unsigned part, float spec[2 * RFFT_BINS],
                       float x[RFFT_N]);
#endif
