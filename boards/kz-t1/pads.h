#ifndef KOZA_PADS_H
#define KOZA_PADS_H
#include <stdbool.h>
#include <stdint.h>

struct t1_ports {
    volatile uint32_t *gpio;
    volatile uint32_t *pads;
};

bool t1_begin(struct t1_ports ports);
bool t1_restore(struct t1_ports ports);
#endif
