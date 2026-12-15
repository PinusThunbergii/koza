#ifndef KOZA_TIMER_H
#define KOZA_TIMER_H

#include <stdint.h>

void timer_start(void);
uint32_t timer_ms(void);
void systick_handler(void);

#endif
