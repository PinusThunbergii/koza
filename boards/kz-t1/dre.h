#ifndef KOZA_T1_DRE_H
#define KOZA_T1_DRE_H
// Calibration-derived codec words of the one T1 on the bench, and the DAC
// DRE enable bits. Facts: docs/codec-interface.md sections 3 and 5.
#include <stdbool.h>

// CRC-32 of the bench unit's calibration record (bytes 8-39), as stored in
// its bytes 4-7. Identifies the unit without copying the record. A
// simulation passes its own synthetic record's CRC.
#ifndef T1_UNIT_CRC
#define T1_UNIT_CRC 0xa0fd56f6u
#endif

// The 40-byte record at 0x3C07D000 is valid and is this unit's record.
// Without that match the words below must not be applied.
bool t1_dre_unit(void);
// Check the loader values, write the active words with one settle, check them.
bool t1_dre_begin(void);
// DRE_EN: 0xd0 bit 0, checked, then 0xd8 bit 0; or both cleared.
bool t1_dre_enable(bool on);
// Restore the loader values and check them.
bool t1_dre_end(void);
#endif
