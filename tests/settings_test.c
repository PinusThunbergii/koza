#include "settings.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint32_t sector[SETTINGS_SLOTS * SETTINGS_WORDS];
static const struct settings_limits limits = {4, 6};

static void put(unsigned slot, const struct settings *s) {
    settings_encode(s, sector + slot * SETTINGS_WORDS);
}

int main(void) {
    struct settings s = {9, 9, 9};
    unsigned next = 99;
    memset(sector, 0xff, sizeof sector);
    // Erased sector: nothing found, the settings stay, the log starts at 0.
    assert(!settings_find(sector, &limits, &s, &next) && next == 0 && s.level == 9);

    // The last valid record wins; the next slot follows it.
    put(0, &(struct settings){1, 2, 1});
    put(1, &(struct settings){3, 5, 0});
    assert(settings_find(sector, &limits, &s, &next) && next == 2);
    assert(settings_equal(&s, &(struct settings){3, 5, 0}));

    // A torn record (half programmed) is skipped and not overwritten.
    put(2, &(struct settings){0, 1, 1});
    sector[2 * SETTINGS_WORDS + 3] = 0xffffffffu;
    assert(settings_find(sector, &limits, &s, &next) && next == 3);
    assert(settings_equal(&s, &(struct settings){3, 5, 0}));

    // Out-of-range values are refused even with a good CRC.
    put(3, &(struct settings){4, 0, 0});
    put(4, &(struct settings){0, 6, 0});
    put(5, &(struct settings){0, 0, 2});
    assert(settings_find(sector, &limits, &s, &next) && next == 6);
    assert(settings_equal(&s, &(struct settings){3, 5, 0}));

    // Any changed bit fails the record.
    for (unsigned bit = 0; bit < 128; bit++) {
        memset(sector, 0xff, sizeof sector);
        put(0, &(struct settings){2, 3, 1});
        sector[bit / 32] ^= 1u << (bit % 32);
        s = (struct settings){0, 0, 0};
        assert(!settings_find(sector, &limits, &s, &next) && next == 1);
        assert(settings_equal(&s, &(struct settings){0, 0, 0}));
    }

    // A full sector reports SETTINGS_SLOTS, with the last record found.
    memset(sector, 0xff, sizeof sector);
    for (unsigned slot = 0; slot < SETTINGS_SLOTS; slot++)
        put(slot,
            &(struct settings){(uint8_t)(slot % 4), (uint8_t)(slot % 6), (uint8_t)(slot & 1)});
    assert(settings_find(sector, &limits, &s, &next) && next == SETTINGS_SLOTS);
    assert(settings_equal(&s, &(struct settings){3, 3, 1}));
    puts("PASS settings log: last record wins, torn and out-of-range records skipped, full sector");
    return 0;
}
