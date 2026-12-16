#include "eq_input.h"

// GPIO-03/06. Only select the EQ input. Leave LED and GPIO direction untouched.
enum { DIR = 1, MUX = 1, UP = 11 };

void t1_eq_end(struct t1_ports p) {
    p.pads[MUX] = 0xffffffu;
    p.pads[UP] = 0xc0u;
}

bool t1_eq_begin(struct t1_ports p) {
    if (p.gpio[DIR] || p.pads[MUX] != 0xffffffu || p.pads[UP] != 0xc0u)
        return false;
    p.pads[UP] = 0xd0u;
    p.pads[MUX] = 0xf0ffffu;
    if (p.pads[MUX] == 0xf0ffffu && p.pads[UP] == 0xd0u)
        return true;
    t1_eq_end(p);
    return false;
}
