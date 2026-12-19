#ifndef KOZA_MIC_FILTER_H
#define KOZA_MIC_FILTER_H
#include <stdint.h>

// Mains hum filter for the microphone, run by the codec's ADC IIR (IIR_A,
// channel 0) at 48 kHz: a 2nd-order Butterworth high-pass at 80 Hz, then
// notches (Q 5) at 50, 100 and 150 Hz. Each stage is five Q27 words in the
// codec's order {-a1, -a2, b1, b2, b0}, normalized by a0
// (docs/codec-interface.md section 8). The sidetone does not pass through it.
enum { MIC_FILTER_STAGES = 4 };
extern const int32_t mic_filter[MIC_FILTER_STAGES][5];
#endif
