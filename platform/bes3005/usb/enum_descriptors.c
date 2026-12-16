#include "tusb.h"

// Temporary lab identifiers only. One interface with no data endpoints.
static const tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bMaxPacketSize0 = 64,
    .idVendor = 0xcafe,
    .idProduct = 0x4b5a,
    .bcdDevice = 0x0100,
    .iProduct = 1,
    .bNumConfigurations = 1,
};
static const uint8_t config[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUD_CONFIG_DESC_LEN + 9, 0, 100),
    9,
    TUSB_DESC_INTERFACE,
    0,
    0,
    0,
    TUSB_CLASS_VENDOR_SPECIFIC,
    0,
    0,
    0,
};
const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&device;
}
const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    return index ? NULL : config;
}
const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t lang) {
    static const uint16_t language[] = {0x0304, 0x0409};
    static const uint16_t product[] = {0x0312, 'K', 'o', 'z', 'a', ' ', 'R', 'A', 'M'};
    if (!index) {
        return language;
    }
    return index == 1 && lang == language[1] ? product : NULL;
}
