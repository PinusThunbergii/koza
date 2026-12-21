#ifndef KOZA_T1_ANALOG_H
#define KOZA_T1_ANALOG_H
// T1 analog power, output path and microphone front end.
// Facts and order: docs/codec-interface.md sections 2, 5 and 6.
#include <stdbool.h>
#include <stdint.h>

// Power the microphone and the output path with the output gate closed.
// With output, also apply this unit's calibration words and DRE_EN, which
// t1_gate(true) requires; another unit fails with 36 and stays closed.
// On failure t1_analog_status() is nonzero; call t1_analog_end() anyway.
bool t1_analog_begin(bool output);
// Close the gate and undo every start step that was attempted, then hand
// the bus back to the loader. Safe to call after any failure.
void t1_analog_end(void);
// Output gate (analog page 0, 0x86 bit 4). Open only on verified silence,
// and only after t1_analog_begin(true).
bool t1_gate(bool open);
// First failing step, 0 if none.
unsigned t1_analog_status(void);
// Diagnostic: read an analog register of page 0 or 1 while streaming, or
// first write one of the microphone words (page 0 0x66, 0x67; page 1 0x73,
// 0x79). Page 0 is selected again afterwards. False when not powered or on a
// bus error.
bool t1_peek_analog(unsigned page, uint8_t reg, bool write, uint16_t value, uint16_t *out);
bool t1_peek_pmu(uint8_t reg, uint16_t *out);
#endif
