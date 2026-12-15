#ifndef KOZA_IO_H
#define KOZA_IO_H

#include <stdbool.h>
#include <stdint.h>

void board_init(void);
bool board_pressed(void);
void board_rgb(uint32_t color);

#endif
