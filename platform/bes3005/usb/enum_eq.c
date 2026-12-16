#include "tusb.h"
#include "button.h"
#include "enum_eq.h"

// Both sampling and EP0 callbacks run in the foreground.
static struct button key;
static uint16_t presses, tag;
static uint32_t sampled_ms;

void eq_sample(bool pressed, uint32_t now_ms) {
    if (button_sample(&key, pressed, now_ms))
        ++presses;
    sampled_ms = now_ms;
}

bool tud_vendor_control_xfer_cb(uint8_t port, uint8_t stage, const tusb_control_request_t *r) {
    static uint8_t reply[10];
    if (stage != CONTROL_STAGE_SETUP)
        return true;
    if (port || !tud_mounted() || r->wIndex)
        return false;
    if (r->bmRequestType == 0x40 && r->bRequest == 0x51 && !r->wLength) {
        tag = r->wValue;
        return tud_control_status(port, r);
    }
    if (r->bmRequestType != 0xc0 || r->bRequest != 0x52 || r->wValue || r->wLength != sizeof reply)
        return false;
    reply[0] = 1;
    reply[1] = key.raw | (key.stable << 1);
    reply[2] = (uint8_t)tag;
    reply[3] = (uint8_t)(tag >> 8);
    reply[4] = (uint8_t)presses;
    reply[5] = (uint8_t)(presses >> 8);
    for (unsigned i = 0; i < 4; ++i)
        reply[6 + i] = (uint8_t)(sampled_ms >> (8 * i));
    return tud_control_xfer(port, r, reply, sizeof reply);
}
