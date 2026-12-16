#ifndef KOZA_TIMER_H
#define KOZA_TIMER_H

#include <stdint.h>

void timer_start(void);
uint32_t timer_ms(void);
// Foreground only. Enter with interrupts enabled.
void timer_wait(uint32_t last);
void systick_handler(void);

#endif
