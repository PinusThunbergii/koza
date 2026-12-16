#include "tusb.h"
#include "button.h"
#include "enum_eq.h"
#include "io.h"
#include "gesture.h"

// Both sampling and EP0 callbacks run in the foreground.
static struct button key;
static uint16_t presses, tag;
static uint32_t sampled_ms;

static struct gesture_state gestures;
static uint16_t mapping = 0x666u;
static uint8_t color, last_event;
static uint16_t events;

enum { OFF = 0, BLUE = 1, GREEN = 2, RED = 4, NEXT = 5, IGNORE = 6 };

static bool valid_color(unsigned value) {
    return value == OFF || value == BLUE || value == GREEN || value == RED;
}

static bool valid_map(uint16_t value) {
    for (unsigned i = 0; i < 3; ++i) {
        unsigned action = value & 15u;
        if (!valid_color(action) && action != NEXT && action != IGNORE)
            return false;
        value >>= 4;
    }
    return value == 0;
}

static void set_color(uint8_t value) {
    color = value;
    board_rgb(value);
}

void eq_sample(bool pressed, uint32_t now_ms) {
    if (button_sample(&key, pressed, now_ms))
        ++presses;
    sampled_ms = now_ms;
    enum gesture event = gesture_sample(&gestures, key.stable, now_ms);
    if (event == GESTURE_NONE)
        return;
    ++events;
    last_event = (uint8_t)event;
    uint8_t action = (mapping >> (4u * (event - 1u))) & 15u;
    if (action == NEXT)
        action = color == BLUE ? GREEN : color == GREEN ? RED : BLUE;
    if (action != IGNORE)
        set_color(action);
}

bool tud_vendor_control_xfer_cb(uint8_t port, uint8_t stage, const tusb_control_request_t *r) {
    static uint8_t reply[10];
    if (stage != CONTROL_STAGE_SETUP)
        return true;
    if (port || !tud_mounted() || r->wIndex)
        return false;
    if (r->bmRequestType == 0x40 && !r->wLength) {
        if (r->bRequest == 0x51)
            tag = r->wValue;
        else if (r->bRequest == 0x53 && valid_color(r->wValue))
            set_color((uint8_t)r->wValue);
        else if (r->bRequest == 0x54 && valid_map(r->wValue))
            mapping = r->wValue;
        else
            return false;
        return tud_control_status(port, r);
    }
    if (r->bmRequestType == 0xc0 && r->bRequest == 0x55 && !r->wValue && r->wLength == 8) {
        reply[0] = 1;
        reply[1] = color;
        reply[2] = board_rgb_level();
        reply[3] = last_event;
        reply[4] = (uint8_t)mapping;
        reply[5] = (uint8_t)(mapping >> 8);
        reply[6] = (uint8_t)events;
        reply[7] = (uint8_t)(events >> 8);
        return tud_control_xfer(port, r, reply, 8);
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
