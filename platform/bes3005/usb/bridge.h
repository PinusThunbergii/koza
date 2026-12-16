#ifndef KOZA_BRIDGE_H
#define KOZA_BRIDGE_H
#include <stdint.h>

enum { BRIDGE_PACKETS = 3000, BRIDGE_SIGNATURE = 0x4b5a, BRIDGE_SUCCESS = 2 };
void bridge_packet(const int16_t *samples);
void bridge_poll(void);
void bridge_cancel(void);
void bridge_report(uint16_t *packet);
#endif
