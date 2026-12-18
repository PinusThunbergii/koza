#ifndef KOZA_BRIDGE_H
#define KOZA_BRIDGE_H
#include <stdint.h>

enum { BRIDGE_PACKETS = 3000, BRIDGE_SIGNATURE = 0x4b5a, BRIDGE_SUCCESS = 2 };
#if defined(KOZA_SIM_STREAM) || defined(KOZA_USB_MIXER) || defined(KOZA_USB_PLAYER)
#define KOZA_STREAM 1
#ifdef KOZA_USB_EQ
void bridge_key(unsigned pressed, uint32_t ms);
#endif
void bridge_open(void);
void bridge_interface_close(void);
void bridge_gain(unsigned gain_q15);
void bridge_stop(void);
#endif
#ifdef KOZA_SIM_STREAM
void bridge_init(void);
void bridge_playback_init(void);
void bridge_reopen(void);
void bridge_feed(const uint8_t *data);
void bridge_close(void);
#endif
void bridge_packet(const int16_t *samples);
void bridge_poll(void);
void bridge_cancel(void);
void bridge_report(uint16_t *packet);
#endif
