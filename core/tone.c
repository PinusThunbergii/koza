#include "tone.h"

enum { QUARTER = 300, PERIOD = 4 * QUARTER, STEP = 11 };
_Static_assert(STEP * 48000 == 440 * PERIOD, "phase step");
_Static_assert(PCM_BLOCK == 48 && OUTPUT_RAMP_FRAMES % PCM_BLOCK == 0, "whole ms blocks");

// round(32767 * sin(i * pi / 600)), including both endpoints.
static const int16_t quarter[] = {
    0,     172,   343,   515,   686,   858,   1029,  1201,  1372,  1544,  1715,  1886,  2057,
    2229,  2400,  2571,  2742,  2913,  3084,  3254,  3425,  3596,  3766,  3937,  4107,  4277,
    4447,  4617,  4787,  4956,  5126,  5295,  5465,  5634,  5803,  5971,  6140,  6308,  6477,
    6645,  6813,  6980,  7148,  7315,  7482,  7649,  7816,  7983,  8149,  8315,  8481,  8646,
    8812,  8977,  9142,  9306,  9471,  9635,  9799,  9962,  10126, 10289, 10451, 10614, 10776,
    10938, 11099, 11261, 11422, 11582, 11743, 11903, 12062, 12222, 12381, 12539, 12698, 12856,
    13013, 13171, 13328, 13484, 13640, 13796, 13952, 14107, 14261, 14415, 14569, 14723, 14876,
    15029, 15181, 15333, 15484, 15635, 15786, 15936, 16085, 16235, 16384, 16532, 16680, 16827,
    16974, 17121, 17267, 17412, 17557, 17702, 17846, 17990, 18133, 18276, 18418, 18559, 18701,
    18841, 18981, 19121, 19260, 19398, 19537, 19674, 19811, 19947, 20083, 20218, 20353, 20487,
    20621, 20754, 20886, 21018, 21150, 21280, 21411, 21540, 21669, 21798, 21925, 22053, 22179,
    22305, 22431, 22555, 22679, 22803, 22926, 23048, 23170, 23291, 23411, 23531, 23650, 23768,
    23886, 24003, 24120, 24235, 24351, 24465, 24579, 24692, 24804, 24916, 25027, 25138, 25247,
    25356, 25465, 25572, 25679, 25785, 25891, 25996, 26100, 26203, 26306, 26408, 26509, 26610,
    26709, 26808, 26907, 27004, 27101, 27197, 27292, 27387, 27481, 27574, 27666, 27758, 27848,
    27938, 28028, 28116, 28204, 28291, 28377, 28462, 28547, 28631, 28714, 28796, 28878, 28958,
    29038, 29117, 29196, 29273, 29350, 29426, 29501, 29575, 29648, 29721, 29793, 29864, 29934,
    30004, 30072, 30140, 30207, 30273, 30338, 30402, 30466, 30529, 30591, 30652, 30712, 30771,
    30830, 30888, 30944, 31000, 31056, 31110, 31163, 31216, 31268, 31318, 31368, 31418, 31466,
    31513, 31560, 31606, 31650, 31694, 31738, 31780, 31821, 31862, 31901, 31940, 31978, 32015,
    32051, 32086, 32121, 32154, 32187, 32218, 32249, 32279, 32308, 32336, 32364, 32390, 32415,
    32440, 32464, 32487, 32509, 32530, 32550, 32569, 32587, 32605, 32622, 32637, 32652, 32666,
    32679, 32691, 32702, 32713, 32722, 32731, 32738, 32745, 32751, 32756, 32760, 32763, 32765,
    32767, 32767};
_Static_assert(sizeof quarter / sizeof quarter[0] == QUARTER + 1, "quarter wave");

static int16_t sample(unsigned phase) {
    unsigned offset = phase % (2 * QUARTER);
    int16_t value = quarter[offset <= QUARTER ? offset : 2 * QUARTER - offset];
    return phase < 2 * QUARTER ? value : (int16_t)-value;
}

static bool abort_tone(struct tone *tone, struct stereo *block) {
    dac_event_apply(&tone->dac, DAC_FAILURE);
    if (block)
        for (unsigned i = 0; i < PCM_BLOCK; ++i)
            block[i] = (struct stereo){0};
    return false;
}

bool tone_render(struct tone *tone, struct stereo block[PCM_BLOCK]) {
    struct dac *dac = &tone->dac;
    const unsigned fade = TONE_BLOCKS - OUTPUT_RAMP_FRAMES / PCM_BLOCK;
    if (!block || tone->blocks >= TONE_BLOCKS ||
        (tone->channel != TONE_LEFT && tone->channel != TONE_RIGHT) ||
        dac->level.gain_q15 > TONE_GAIN_Q15 || dac->level.target_q15 > TONE_GAIN_Q15 ||
        dac->request != (tone->blocks <= fade ? DAC_PLAY : DAC_FADE))
        return abort_tone(tone, block);

    if (tone->blocks == fade)
        dac_event_apply(dac, DAC_STOP);
    unsigned phase = tone->blocks * PCM_BLOCK * STEP % PERIOD;
    for (unsigned i = 0; i < PCM_BLOCK; ++i) {
        int16_t value = sample(phase);
        block[i] =
            tone->channel == TONE_LEFT ? (struct stereo){value, 0} : (struct stereo){0, value};
        phase = (phase + STEP) % PERIOD;
    }
    if (!dac_render(dac, block, PCM_BLOCK, TONE_GAIN_Q15))
        return abort_tone(tone, block);
    for (unsigned i = 0; i < PCM_BLOCK; ++i) {
        int value = tone->channel == TONE_LEFT ? block[i].left : block[i].right;
        if (value < -TONE_GAIN_Q15 || value > TONE_GAIN_Q15)
            return abort_tone(tone, block);
    }
    ++tone->blocks;
    if ((dac->request == DAC_DRAIN) != (tone->blocks == TONE_BLOCKS))
        return abort_tone(tone, block);
    return true;
}
