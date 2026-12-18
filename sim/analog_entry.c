// Test entry points for sim/analog.py. Not part of any T1 image.
#include "analog.h"

unsigned sim_begin(void) {
    return t1_analog_begin() ? 0 : t1_analog_status();
}

unsigned sim_gate(unsigned open) {
    return t1_gate(open != 0) ? 0 : t1_analog_status();
}

unsigned sim_end(void) {
    t1_analog_end();
    return t1_analog_status();
}
