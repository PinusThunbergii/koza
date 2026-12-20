#ifndef KOZA_USB_PORT_H
#define KOZA_USB_PORT_H
#include <stdbool.h>
#include <stdint.h>
// Start the millisecond clock behind tusb_time_millis_api().
void port_begin(void);
// Run the DCD handler while TinyUSB has its interrupt enabled. Polling only.
void port_poll(void);
// Off the bus for good: with high speed, hand back the loader's USB state.
void port_end(void);
// Milliseconds since port_begin().
uint32_t port_ms(void);
// Start TinyUSB as a full-speed device on the warm controller.
bool port_start(void);
// One polling iteration: DCD handler, then the TinyUSB task.
void port_task(void);
void port_connect(bool on);
// The host has configured the device.
bool port_mounted(void);
#endif
