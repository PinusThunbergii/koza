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

bool koza_header_valid(const struct koza_image_header *h) {
    if (h->magic != KOZA_IMAGE_MAGIC || h->version != KOZA_IMAGE_VERSION)
        return false;
    if (h->header_crc != koza_crc32(0, (const uint8_t *)h, 28))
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

enum switch_action switch_decide(bool key_held, bool attempt, bool image_ok) {
    return key_held || attempt || !image_ok ? SWITCH_STOCK : SWITCH_KOZA;
}
