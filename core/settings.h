#ifndef KOZA_SETTINGS_H
#define KOZA_SETTINGS_H
// The user's settings kept across power cycles: a log of 16-byte records in
// one 4 KB flash sector. A new record goes into the first erased slot; the
// last valid record wins. When no slot is left the sector is erased and the
// log starts again at slot 0. A torn record (power lost while programming)
// fails its CRC and is skipped. See docs/firmware.md.
#include <stdbool.h>
#include <stdint.h>

struct settings {
    uint8_t level; // transparency level
    uint8_t eq;    // equalizer preset
    uint8_t hum;   // hum filter on the recording, 0 or 1
    uint8_t noise; // recording noise reduction, 0 off, 1 gate, 2 spectral (not in version 1)
};

enum {
    SETTINGS_WORDS = 4,                          // one record
    SETTINGS_SECTOR_BYTES = 4096,                //
    SETTINGS_SLOTS = SETTINGS_SECTOR_BYTES / 16, // records per sector
    SETTINGS_MAGIC = 0x4b530002u,                // "KS", version 2: with the noise gate
    SETTINGS_MAGIC_V1 = 0x4b530001u,             // without it; read, never written
};

// Upper bounds a stored record must respect to be used.
struct settings_limits {
    uint8_t levels, presets;
};

// The record for these settings.
void settings_encode(const struct settings *s, uint32_t record[SETTINGS_WORDS]);
// The last valid record of a sector into *s (unchanged if there is none),
// and the slot for the next record: SETTINGS_SLOTS if the sector is full. A
// version 1 record takes s->noise as it was on entry, the default.
// Returns whether a valid record was found.
bool settings_find(const uint32_t *sector, const struct settings_limits *limits, struct settings *s,
                   unsigned *next);
bool settings_equal(const struct settings *a, const struct settings *b);
#endif
