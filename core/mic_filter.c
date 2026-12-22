#include "mic_filter.h"

// RBJ cookbook biquads at fs = 48 kHz, rounded to Q27; tests/mic_filter_test.c
// recomputes them and checks the response.
const int32_t mic_filter[MIC_FILTER_STAGES][5] = {
    {266447780, -132244662, -266455085, 133227542, 133227542}, // high-pass 80 Hz
    {268254136, -134042154, -268254136, 134129941, 134129941}, // notch 50 Hz
    {268061577, -133866816, -268061577, 134042272, 134042272}, // notch 100 Hz
    {267857809, -133691723, -267857809, 133954725, 133954725}, // notch 150 Hz
};
