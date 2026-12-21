// Host-only TinyUSB exercise. No physical controller.
#include <assert.h>
#include <stdio.h>
#include "tusb.h"
#include "device/dcd.h"

#ifdef KOZA_USB_ENUM
#include "enum_eq.h"
#include "eq_input.h"
#include "io.h"
#include "gesture.h"
static uint8_t level;
void board_rgb(uint32_t color) {
    assert(color == 0 || color == 1 || color == 2 || color == 4);
    level = (uint8_t)color;
}
uint8_t board_rgb_level(void) {
    return level;
}
static const uint8_t device[] = {18,   1,    0,    2, 0, 0, 0, 64, 0xfe,
                                 0xca, 0x5a, 0x4b, 0, 1, 0, 1, 0,  1};
static const uint8_t config[] = {9, 2, 18, 0, 1, 1, 0, 128, 50, 9, 4, 0, 0, 0, 255, 0, 0, 0};
#else
static const tusb_desc_device_t device = {.bLength = sizeof(tusb_desc_device_t),
                                          .bDescriptorType = TUSB_DESC_DEVICE,
                                          .bcdUSB = 0x0200,
                                          .bMaxPacketSize0 = 64,
                                          .bNumConfigurations = 1};
static const uint8_t report[] = {TUD_HID_REPORT_DESC_CONSUMER()};
static const uint8_t config[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN, 0, 100),
    TUD_HID_DESCRIPTOR(0, 0, HID_ITF_PROTOCOL_NONE, sizeof(report), 0x83, 8, 4)};

const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&device;
}
const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    return index ? NULL : config;
}
const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t lang) {
    return NULL;
}
const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    assert(instance == 0);
    return report;
}
uint16_t tud_hid_get_report_cb(uint8_t i, uint8_t id, hid_report_type_t t, uint8_t *buf,
                               uint16_t n) {
    return 0;
}
void tud_hid_set_report_cb(uint8_t i, uint8_t id, hid_report_type_t t, const uint8_t *buf,
                           uint16_t n) {
    assert(false);
}

#endif
static struct {
    bool pending;
    uint8_t endpoint;
    uint16_t size;
    uint8_t data[64];
} transfer;
static unsigned opened, stalls;
static uint8_t address;

uint32_t tusb_time_millis_api(void) {
    return 0;
}
bool dcd_init(uint8_t port, const tusb_rhport_init_t *init) {
    return port == 0 && init->role == TUSB_ROLE_DEVICE;
}
void dcd_int_enable(uint8_t port) {
    assert(port == 0);
}
void dcd_int_disable(uint8_t port) {
    assert(port == 0);
}
void dcd_sof_enable(uint8_t port, bool enable) {
    assert(!enable);
}
void dcd_edpt_close_all(uint8_t port) {
    assert(port == 0);
}
void dcd_edpt_stall(uint8_t port, uint8_t ep) {
    assert((ep & 0x7f) == 0);
    ++stalls;
}
void dcd_edpt_clear_stall(uint8_t port, uint8_t ep) {
    assert(false);
}
bool dcd_edpt_open(uint8_t port, const tusb_desc_endpoint_t *ep) {
    assert(ep->bEndpointAddress == 0x83 && ep->wMaxPacketSize == 8);
    ++opened;
    return true;
}
bool dcd_edpt_iso_alloc(uint8_t port, uint8_t ep, uint16_t bytes) {
    assert(false);
}
bool dcd_edpt_iso_activate(uint8_t port, const tusb_desc_endpoint_t *ep) {
    assert(false);
}
bool dcd_edpt_xfer(uint8_t port, uint8_t ep, uint8_t *data, uint16_t n, bool is_isr) {
    assert(port == 0 && !transfer.pending && n <= sizeof transfer.data);
    transfer.pending = true;
    transfer.endpoint = ep;
    transfer.size = n;
    if (n)
        memcpy(transfer.data, data, n);
    return true;
}
void dcd_set_address(uint8_t port, uint8_t addr) {
    address = addr;
    assert(dcd_edpt_xfer(port, 0x80, NULL, 0, false));
}
static void complete(uint8_t ep, const void *data, uint16_t n) {
    assert(transfer.pending && transfer.endpoint == ep && transfer.size == n);
    if (n)
        assert(memcmp(transfer.data, data, n) == 0);
    transfer.pending = false;
    dcd_event_xfer_complete(0, ep, n, XFER_RESULT_SUCCESS, true);
    tud_task_ext(0, false);
}
static void indexed_request(uint8_t type, uint8_t code, uint16_t value, uint8_t index,
                            uint8_t length) {
    uint8_t setup[] = {type, code, (uint8_t)value, (uint8_t)(value >> 8), index, 0, length, 0};
    dcd_event_setup_received(0, setup, true);
    tud_task_ext(0, false);
}
static void request(uint8_t type, uint8_t code, uint16_t value, uint8_t length) {
    indexed_request(type, code, value, 0, length);
}
static void descriptor(uint8_t type, uint8_t id, const void *data, uint8_t size) {
    request(type, TUSB_REQ_GET_DESCRIPTOR, (uint16_t)(id << 8), size);
    complete(0x80, data, size);
    complete(0, NULL, 0);
}
#ifdef KOZA_USB_ENUM
static void snapshot(unsigned flags, unsigned count, unsigned ms) {
    const uint8_t data[] = {1, flags, 0x34, 0x12, count, 0, ms, ms >> 8, 0, 0};
    request(0xc0, 0x52, 0, sizeof data);
    complete(0x80, data, sizeof data);
    complete(0, NULL, 0);
}
static void command(uint8_t code, uint16_t value) {
    request(0x40, code, value, 0);
    complete(0x80, NULL, 0);
}
static void status(uint8_t color, uint16_t map, uint8_t event, uint8_t count) {
    const uint8_t data[] = {1, color, level, event, (uint8_t)map, (uint8_t)(map >> 8), count, 0};
    request(0xc0, 0x55, 0, sizeof data);
    complete(0x80, data, sizeof data);
    complete(0, NULL, 0);
}
static void edge(bool down, unsigned t) {
    eq_sample(down, t - 20);
    eq_sample(down, t);
}
static void test_rgb(void) {
    eq_sample(false, 1600);
    status(0, 0x666, 1, 2);
    command(0x53, 4);
    command(0x54, 0x425);
    request(0x40, 0x53, 3, 0);
    request(0x40, 0x53, 0x101, 0);
    request(0x40, 0x54, 0x1000, 0);
    request(0x40, 0x54, 0x471, 0);
    request(0xc0, 0x55, 0, 7);
    assert(stalls == 10 && !transfer.pending);
    stalls = 0;
    assert(level == 4);
    level = 0;
    status(4, 0x425, 1, 2);
    edge(true, 1700);
    edge(false, 1800);
    eq_sample(false, 2099);
    status(4, 0x425, 1, 2);
    eq_sample(false, 2100);
    assert(level == 1);
    status(1, 0x425, 1, 3);
    edge(true, 2200);
    edge(false, 2300);
    edge(true, 2599);
    edge(false, 2700);
    assert(level == 2);
    status(2, 0x425, 2, 4);
    edge(true, 2800);
    eq_sample(true, 3449);
    status(2, 0x425, 2, 4);
    eq_sample(true, 3450);
    assert(level == 4);
    eq_sample(true, 4200);
    edge(false, 4300);
    eq_sample(false, 4700);
    status(4, 0x425, 3, 5);
    command(0x53, 0);
    assert(!level);
    struct gesture_state g = {0};
    assert(gesture_sample(&g, true, UINT32_MAX - 100) == GESTURE_NONE);
    assert(gesture_sample(&g, false, UINT32_MAX - 50) == GESTURE_NONE);
    assert(gesture_sample(&g, true, 249) == GESTURE_TAP);
    assert(gesture_sample(&g, false, 350) == GESTURE_NONE);
    assert(gesture_sample(&g, true, 450) == GESTURE_NONE);
    assert(gesture_sample(&g, false, 1100) == GESTURE_HOLD);
    // With long_hold, a hold counts at release and a long hold fires once
    // at 2 s while down; its release is silent.
    g = (struct gesture_state){.long_hold = true};
    assert(gesture_sample(&g, true, 1000) == GESTURE_NONE);
    assert(gesture_sample(&g, true, 1700) == GESTURE_NONE);
    assert(gesture_sample(&g, false, 1800) == GESTURE_HOLD);
    assert(gesture_sample(&g, true, 2000) == GESTURE_NONE);
    assert(gesture_sample(&g, true, 2700) == GESTURE_NONE);
    assert(gesture_sample(&g, true, 3999) == GESTURE_NONE);
    assert(gesture_sample(&g, true, 4000) == GESTURE_LONG);
    assert(gesture_sample(&g, true, 4500) == GESTURE_NONE);
    assert(gesture_sample(&g, false, 4600) == GESTURE_NONE);
    assert(gesture_sample(&g, false, 5000) == GESTURE_NONE);
    // A tap after it is a tap again.
    assert(gesture_sample(&g, true, 5100) == GESTURE_NONE);
    assert(gesture_sample(&g, false, 5180) == GESTURE_NONE);
    assert(gesture_sample(&g, false, 5480) == GESTURE_TAP);
}
static void test_eq(unsigned cycle) {
    uint32_t gpio[2] = {0, 1}, pads[12] = {[1] = 0xffffff, [11] = 0xc0};
    struct t1_ports ports = {gpio, pads};
    assert(!t1_eq_begin(ports) && pads[1] == 0xffffff && pads[11] == 0xc0);
    gpio[1] = 0;
    assert(t1_eq_begin(ports) && pads[1] == 0xf0ffff && pads[11] == 0xd0 && !gpio[1]);
    t1_eq_end(ports);
    assert(pads[1] == 0xffffff && pads[11] == 0xc0);
    if (cycle == 2)
        snapshot(0, 1, 512 + 221);
    request(0x40, 0x51, 0x1234, 0);
    complete(0x80, NULL, 0);
    request(0x40, 0x51, 0xffff, 1);
    request(0xc0, 0x52, 1, 10);
    request(0xc0, 0x52, 0, 11);
    request(0x40, 0x52, 0, 10);
    request(0xc0, 0x53, 0, 10);
    indexed_request(0x40, 0x51, 0xffff, 1, 0);
    indexed_request(0xc0, 0x52, 0, 1, 10);
    assert(stalls == 14 && !transfer.pending);
    stalls = 0;
    unsigned t = cycle * 512;
    eq_sample(true, t);
    eq_sample(true, t + 19);
    snapshot(1, cycle - 1, t + 19);
    eq_sample(true, t + 20);
    snapshot(3, cycle, t + 20);
    eq_sample(true, t + 200);
    snapshot(3, cycle, t + 200);
    eq_sample(false, t + 201);
    snapshot(2, cycle, t + 201);
    eq_sample(false, t + 221);
    snapshot(0, cycle, t + 221);
}
#endif
int main(void) {
    const tusb_rhport_init_t init = {
        .role = TUSB_ROLE_DEVICE, .speed = TUD_OPT_HIGH_SPEED ? TUSB_SPEED_HIGH : TUSB_SPEED_FULL};
    assert(tud_rhport_init(0, &init));
    for (unsigned cycle = 1; cycle <= 2; cycle++) {
        dcd_event_bus_reset(0, init.speed, true);
        tud_task_ext(0, false);
        assert(!tud_mounted());
#ifdef KOZA_USB_ENUM
        request(0x40, 0x51, 0xffff, 0);
        request(0xc0, 0x52, 0, 10);
        assert(stalls == 4 && !transfer.pending);
        stalls = 0;
#endif
        descriptor(0x80, TUSB_DESC_DEVICE, &device, 8);
        request(0, TUSB_REQ_SET_ADDRESS, cycle, 0);
        complete(0x80, NULL, 0);
        assert(address == cycle);
        descriptor(0x80, TUSB_DESC_DEVICE, &device, sizeof device);
        descriptor(0x80, TUSB_DESC_CONFIGURATION, config, sizeof config);
        request(0, TUSB_REQ_SET_CONFIGURATION, 1, 0);
        complete(0x80, NULL, 0);
#ifdef KOZA_USB_ENUM
        assert(tud_mounted() && !opened);
        test_eq(cycle);
        if (cycle == 2)
            test_rgb();
        const uint16_t product[] = {0x0312, 'K', 'o', 'z', 'a', ' ', 'R', 'A', 'M'};
        assert(!memcmp(tud_descriptor_string_cb(1, 0x409), product, sizeof product));
        assert(!tud_descriptor_string_cb(2, 0x409));
#else
        assert(tud_mounted() && opened == cycle);
        descriptor(0x81, HID_DESC_TYPE_REPORT, report, sizeof report);
        const uint8_t play_pause[] = {0xcd, 0};
        assert(tud_hid_report(0, play_pause, sizeof play_pause));
        complete(0x83, play_pause, sizeof play_pause);
        const uint8_t release[] = {0, 0};
        assert(tud_hid_report(0, release, sizeof release));
        complete(0x83, release, sizeof release);
#endif
        assert(!transfer.pending && !stalls);
    }
    puts(TUD_OPT_HIGH_SPEED ? "PASS HS EP0 and HID press/release"
                            : "PASS FS EP0, descriptors, EQ, RGB, gestures, stalls and recovery");
}
