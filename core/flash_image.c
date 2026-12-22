#include "flash_image.h"

uint32_t koza_crc32(uint32_t crc, const uint8_t *data, size_t length) {
    // Bitwise: no table, so the switch stays small. About 40 ms for the
    // headset image at 24 MHz.
    crc = ~crc;
    for (size_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

uint32_t koza_header_read(const uint32_t *words, struct koza_image_header *h) {
    uint32_t *out = (uint32_t *)h;
    for (unsigned i = 0; i < KOZA_HEADER_WORDS; i++)
        out[i] = words[i];
    if (h->magic != KOZA_IMAGE_MAGIC)
        return 0;
    if (h->version == KOZA_IMAGE_VERSION)
        return 4u * KOZA_HEADER_WORDS;
    if (h->version != KOZA_IMAGE_VERSION_1)
        return 0;
    h->header_crc = words[7];
    h->sequence = 0;
    return 4u * KOZA_HEADER_WORDS_1;
}

bool koza_header_valid(const struct koza_image_header *h) {
    if (h->magic != KOZA_IMAGE_MAGIC ||
        (h->version != KOZA_IMAGE_VERSION && h->version != KOZA_IMAGE_VERSION_1))
        return false;
    const size_t covered = h->version == KOZA_IMAGE_VERSION ? 32 : 28;
    if (h->header_crc != koza_crc32(0, (const uint8_t *)h, covered))
        return false;
    // Bounds without overflow: load and length are checked separately first.
    if (h->load < KOZA_IMAGE_RAM_LOW || h->load >= KOZA_IMAGE_RAM_HIGH || h->load % 4 ||
        h->length == 0 || h->length % 4 || h->length > KOZA_IMAGE_RAM_HIGH - h->load)
        return false;
    const uint32_t end = h->load + h->length;
    if (!(h->entry & 1u) || (h->entry & ~1u) < h->load || (h->entry & ~1u) >= end)
        return false;
    if (h->stack <= KOZA_IMAGE_RAM_LOW || h->stack > KOZA_IMAGE_RAM_HIGH || h->stack % 8)
        return false;
    return true;
}

bool koza_image_valid(const struct koza_image_header *h, const uint8_t *payload) {
    return koza_header_valid(h) && h->crc == koza_crc32(0, payload, h->length);
}

unsigned koza_slot_first(bool ok0, uint32_t sequence0, bool ok1, uint32_t sequence1) {
    if (ok0 != ok1)
        return ok1 ? 1u : 0u;
    return ok1 && sequence1 > sequence0 ? 1u : 0u;
}

enum switch_action switch_decide(bool key_held, bool attempt, bool image_ok) {
    return key_held || attempt || !image_ok ? SWITCH_STOCK : SWITCH_KOZA;
}
