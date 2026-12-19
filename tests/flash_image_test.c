#include "flash_image.h"
#include <assert.h>
#include <string.h>

static uint8_t payload[64];

static struct koza_image_header good(void) {
    struct koza_image_header h = {KOZA_IMAGE_MAGIC, KOZA_IMAGE_VERSION, 0x20006400u, sizeof payload,
                                  0x20006401u,      0x2000a000u,        0,           0};
    h.crc = koza_crc32(0, payload, sizeof payload);
    h.header_crc = koza_crc32(0, (const uint8_t *)&h, 28);
    return h;
}

static bool valid_after(void (*change)(struct koza_image_header *), bool rehash) {
    struct koza_image_header h = good();
    change(&h);
    if (rehash)
        h.header_crc = koza_crc32(0, (const uint8_t *)&h, 28);
    return koza_image_valid(&h, payload);
}

static void magic(struct koza_image_header *h) {
    h->magic ^= 1u;
}
static void version(struct koza_image_header *h) {
    h->version = 2;
}
static void low(struct koza_image_header *h) {
    h->load = 0x20005ffcu;
}
static void high(struct koza_image_header *h) {
    h->load = 0x20018000u;
}
static void unaligned(struct koza_image_header *h) {
    h->load += 2;
    h->entry += 2;
}
static void empty(struct koza_image_header *h) {
    h->length = 0;
}
static void odd_length(struct koza_image_header *h) {
    h->length = 62;
}
static void wraps(struct koza_image_header *h) {
    h->length = 0xfffffff0u;
}
static void reaches_rx(struct koza_image_header *h) {
    h->load = 0x20017fc4u;
    h->entry = h->load | 1u;
}
static void arm_entry(struct koza_image_header *h) {
    h->entry &= ~1u;
}
static void entry_after(struct koza_image_header *h) {
    h->entry = (h->load + h->length) | 1u;
}
static void entry_before(struct koza_image_header *h) {
    h->entry = (h->load - 4) | 1u;
}
static void stack_low(struct koza_image_header *h) {
    h->stack = KOZA_IMAGE_RAM_LOW;
}
static void stack_high(struct koza_image_header *h) {
    h->stack = KOZA_IMAGE_RAM_HIGH + 8;
}
static void stack_odd(struct koza_image_header *h) {
    h->stack -= 4;
}
static void payload_crc(struct koza_image_header *h) {
    h->crc ^= 0x80000000u;
}
static void nothing(struct koza_image_header *h) {
    (void)h;
}

int main(void) {
    // zlib.crc32 check value.
    assert(koza_crc32(0, (const uint8_t *)"123456789", 9) == 0xcbf43926u);
    assert(koza_crc32(koza_crc32(0, (const uint8_t *)"1234", 4), (const uint8_t *)"56789", 5) ==
           0xcbf43926u);
    for (unsigned i = 0; i < sizeof payload; i++)
        payload[i] = (uint8_t)(i * 37u + 1u);
    assert(valid_after(nothing, false));
    // Any header word changed without its CRC is refused.
    assert(!valid_after(stack_odd, false));
    void (*const refused[])(struct koza_image_header *) = {
        magic,      version,    low,        high,       unaligned,   empty,
        odd_length, wraps,      reaches_rx, arm_entry,  entry_after, entry_before,
        stack_low,  stack_high, stack_odd,  payload_crc};
    for (unsigned i = 0; i < sizeof refused / sizeof refused[0]; i++)
        assert(!valid_after(refused[i], true));
    struct koza_image_header h = good();
    payload[17] ^= 4u;
    assert(!koza_image_valid(&h, payload));
    payload[17] ^= 4u;
    assert(koza_image_valid(&h, payload));
    // Only a clean start with a good image goes to Koza.
    for (unsigned k = 0; k < 8; k++) {
        const bool key = k & 1u, attempt = k & 2u, ok = k & 4u;
        assert(switch_decide(key, attempt, ok) == (k == 4 ? SWITCH_KOZA : SWITCH_STOCK));
    }
    return 0;
}
