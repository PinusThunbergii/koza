#ifndef KOZA_T1_ANALOG_H
#define KOZA_T1_ANALOG_H
// T1 analog power, output path and microphone front end.
// Facts and order: docs/codec-interface.md sections 2, 5 and 6.
#include <stdbool.h>
#include <stdint.h>

// Power the microphone and the output path with the output gate closed.
// On failure t1_analog_status() is nonzero; call t1_analog_end() anyway.
bool t1_analog_begin(void);
// Close the gate and undo every start step that was attempted, then hand
// the bus back to the loader. Safe to call after any failure.
void t1_analog_end(void);
// Output gate (analog page 0, 0x86 bit 4). Open only on verified silence.
bool t1_gate(bool open);
// First failing step, 0 if none.
unsigned t1_analog_status(void);
#endif
