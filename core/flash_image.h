#ifndef KOZA_FLASH_IMAGE_H
#define KOZA_FLASH_IMAGE_H
// The Koza image the flash switch starts: a 32-byte header and the RAM image
// that the bench otherwise loads, copied to its load address before the jump.
// See docs/standalone-boot.md.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    KOZA_IMAGE_MAGIC = 0x415a4f4bu, // "KOZA"
    // Version 2 adds the sequence: of two good images the switch starts the
    // one with the higher sequence. Version 1 (no sequence) counts as 0.
    KOZA_IMAGE_VERSION = 2u,
    KOZA_IMAGE_VERSION_1 = 1u,
    // Where the image may land: the headset image's RAM, below the engine's RX
    // slots at 0x20018000 (docs/hardware.md).
    KOZA_IMAGE_RAM_LOW = 0x20006000u,
    KOZA_IMAGE_RAM_HIGH = 0x20018000u,
};

// In flash: version 2 is the nine words below (36 bytes); version 1 has no
// sequence word and its header CRC follows the CRC of the payload (32 bytes).
struct koza_image_header {
    uint32_t magic;
    uint32_t version;
    uint32_t load;       // RAM address of the first payload byte
    uint32_t length;     // payload bytes, a multiple of 4
    uint32_t entry;      // Thumb address inside the payload
    uint32_t stack;      // initial MSP, inside the image RAM
    uint32_t crc;        // CRC-32 of the payload
    uint32_t sequence;   // version 2: higher is newer
    uint32_t header_crc; // CRC-32 of the words above
};
_Static_assert(sizeof(struct koza_image_header) == 36, "header layout");
enum { KOZA_HEADER_WORDS = 9, KOZA_HEADER_WORDS_1 = 8 };

// Fill *h from the first header words in flash (at least KOZA_HEADER_WORDS
// readable): the header's size in bytes, where the payload starts, or 0 if
// the magic or version is unknown. Nothing else is checked here.
uint32_t koza_header_read(const uint32_t *words, struct koza_image_header *h);
// CRC-32 (IEEE, reflected, as zlib.crc32): start with 0.
uint32_t koza_crc32(uint32_t crc, const uint8_t *data, size_t length);
// The header alone is usable: its CRC, and a payload that fits the image RAM.
bool koza_header_valid(const struct koza_image_header *header);
// The header and the payload that follows it are a usable image.
bool koza_image_valid(const struct koza_image_header *header, const uint8_t *payload);

// Two image slots: the one to try first. A slot with a usable header goes
// before one without; of two usable ones the higher sequence, slot 0 on a tie.
unsigned koza_slot_first(bool ok0, uint32_t sequence0, bool ok1, uint32_t sequence1);

enum switch_action { SWITCH_STOCK, SWITCH_KOZA };
// key_held: the EQ key is down at power-up. attempt: the previous start of
// Koza never reported itself healthy (boot mode bit 31 still set).
enum switch_action switch_decide(bool key_held, bool attempt, bool image_ok);
#endif
