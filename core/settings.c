#include "settings.h"
#include "flash_image.h"

static uint32_t packed(const struct settings *s) {
    return s->level | (uint32_t)s->eq << 8 | (uint32_t)s->hum << 16 | (uint32_t)s->noise << 24;
}

void settings_encode(const struct settings *s, uint32_t record[SETTINGS_WORDS]) {
    record[0] = SETTINGS_MAGIC;
    record[1] = packed(s);
    record[2] = ~record[1];
    record[3] = koza_crc32(0, (const uint8_t *)record, 12);
}

static bool erased(const uint32_t *r) {
    for (unsigned i = 0; i < SETTINGS_WORDS; i++)
        if (r[i] != 0xffffffffu)
            return false;
    return true;
}

static bool decode(const uint32_t *r, const struct settings_limits *limits, uint8_t noise,
                   struct settings *s) {
    const bool v1 = r[0] == SETTINGS_MAGIC_V1;
    if ((r[0] != SETTINGS_MAGIC && !v1) || r[2] != ~r[1] || (v1 && r[1] >> 24) ||
        koza_crc32(0, (const uint8_t *)r, 12) != r[3])
        return false;
    const struct settings got = {(uint8_t)r[1], (uint8_t)(r[1] >> 8), (uint8_t)(r[1] >> 16),
                                 v1 ? noise : (uint8_t)(r[1] >> 24)};
    if (got.level >= limits->levels || got.eq >= limits->presets || got.hum > 1 || got.noise > 1)
        return false;
    *s = got;
    return true;
}

bool settings_find(const uint32_t *sector, const struct settings_limits *limits, struct settings *s,
                   unsigned *next) {
    bool found = false;
    const uint8_t noise = s->noise; // the default, for version 1 records
    *next = 0;
    for (unsigned slot = 0; slot < SETTINGS_SLOTS; slot++) {
        const uint32_t *r = sector + slot * SETTINGS_WORDS;
        if (erased(r))
            continue;
        *next = slot + 1; // never program over a used or torn slot
        found = decode(r, limits, noise, s) || found;
    }
    return found;
}

bool settings_equal(const struct settings *a, const struct settings *b) {
    return packed(a) == packed(b);
}
