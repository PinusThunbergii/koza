#ifndef KOZA_SPEAKER_H
#define KOZA_SPEAKER_H
#include "tusb.h"
enum { SPEAKER_UNIT = 7 };
void speaker_apply(void);
bool speaker_get(uint8_t port, const tusb_control_request_t *request);
#endif
