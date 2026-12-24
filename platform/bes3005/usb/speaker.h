#ifndef KOZA_SPEAKER_H
#define KOZA_SPEAKER_H
#include "tusb.h"
enum { SPEAKER_UNIT = 7, MIC_UNIT = 8 };
void speaker_apply(void);
// Headset builds: the microphone feature unit sets the capture gain.
void mic_apply(void);
bool speaker_get(uint8_t port, const tusb_control_request_t *request);
// SET_CUR of the playback clock (audio_clock.c).
bool clock_set(const tusb_control_request_t *request, const uint8_t *value);
#endif
