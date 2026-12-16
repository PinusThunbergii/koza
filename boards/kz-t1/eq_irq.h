#ifndef KOZA_EQ_IRQ_H
#define KOZA_EQ_IRQ_H
#include <stdint.h>
enum { EQ_IRQ = 9 };
void eq_handler(void);
uint32_t eq_window(void);
#endif
