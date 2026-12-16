// Simulate configuration, clock discovery and isochronous IN completions.
#include <assert.h>
#include <stdio.h>
#include "tusb.h"
#include "device/dcd.h"
#ifdef KOZA_USB_DUPLEX
#include "duplex.c"
static uint8_t *out_buffer;
static unsigned received;
#else
#include "tone.c"
#endif

static uint8_t ctrl[64], address;
static unsigned length, packets;
static bool pending, streaming;

uint32_t tusb_time_millis_api(void) {
    return 0;
}
bool dcd_init(uint8_t port, const tusb_rhport_init_t *init) {
    return !port && init->speed == TUSB_SPEED_FULL;
}
void dcd_int_enable(uint8_t port) {
    assert(!port);
}
void dcd_int_disable(uint8_t port) {
    assert(!port);
}
void dcd_sof_enable(uint8_t port, bool enable) {
    assert(!enable);
}
void dcd_edpt_close_all(uint8_t port) {
    assert(!port);
}
void dcd_edpt_stall(uint8_t port, uint8_t ep) {
    assert(false);
}
void dcd_edpt_clear_stall(uint8_t port, uint8_t ep) {
    assert(ep == 0x81 || ep == 2);
}
bool dcd_edpt_open(uint8_t port, const tusb_desc_endpoint_t *ep) {
    assert(false);
}
bool dcd_edpt_iso_activate(uint8_t port, const tusb_desc_endpoint_t *ep) {
#ifdef KOZA_USB_DUPLEX
    if (ep->bEndpointAddress == 2) {
        assert(!port && ep->wMaxPacketSize == 192 && ep->bInterval == 1);
        return true;
    }
#endif
    assert(!port && ep->bEndpointAddress == 0x81 && ep->wMaxPacketSize == 96 && ep->bInterval == 1);
    streaming = true;
    return true;
}
bool dcd_edpt_xfer(uint8_t port, uint8_t ep, uint8_t *data, uint16_t n, bool is_isr) {
    assert(!port);
#ifdef KOZA_USB_DUPLEX
    if (ep == 2) {
        assert(n == 192 && !out_buffer);
        out_buffer = data;
        return true;
    }
#endif
    if (ep == 0x81) {
        assert(streaming);
        if (packets < 2)
            assert(!n);
        else {
            assert(n == 96);
            for (int i = 0; i < 48; ++i) {
                int16_t sample;
                memcpy(&sample, data + 2 * i, 2);
#ifdef KOZA_USB_DUPLEX
                assert(sample == (int)(packets - 2) + i);
#else
                assert(sample == (i <= 24 ? i - 12 : 36 - i) * 128);
#endif
            }
        }
        ++packets;
        return true;
    }
    assert(!pending && n <= sizeof ctrl);
    if (n)
        memcpy(ctrl, data, n);
    length = n;
    pending = true;
    return true;
}
void dcd_set_address(uint8_t port, uint8_t addr) {
    address = addr;
    assert(dcd_edpt_xfer(port, 0x80, NULL, 0, false));
}
static void request(uint8_t type, uint8_t code, uint16_t value, uint16_t index, uint8_t n) {
    uint8_t setup[] = {type, code, value, value >> 8, index, index >> 8, n, 0};
    dcd_event_setup_received(0, setup, true);
    tud_task_ext(0, false);
    assert(pending && length == n);
    pending = false;
    dcd_event_xfer_complete(0, 0x80, n, XFER_RESULT_SUCCESS, true);
    tud_task_ext(0, false);
    if (n) {
        assert(pending && !length);
        pending = false;
        dcd_event_xfer_complete(0, 0, 0, XFER_RESULT_SUCCESS, true);
        tud_task_ext(0, false);
    }
}
int main(void) {
#ifdef KOZA_USB_DUPLEX
    fixture.gdfifocfg = 0x03c80400;
    koza_duplex_fifo_init();
    assert(fixture.grxfsiz == 128 && fixture.dieptxf0 == 0x00210080 &&
           fixture.dieptxf[0] == 0x002000a1);
    assert(dcd_edpt_iso_alloc(0, 2, 192));
    fixture.grxfsiz = 61;
    assert(!dcd_edpt_iso_alloc(0, 2, 192));
    koza_duplex_fifo_init();
#else
    fixture.dieptxf[0] = 0x0020005e;
#endif
    assert(!dcd_edpt_iso_alloc(0, 0x82, 96) && !dcd_edpt_iso_alloc(0, 0x81, 128));
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
    assert(tud_rhport_init(0, &init));
    dcd_event_bus_reset(0, TUSB_SPEED_FULL, true);
    tud_task_ext(0, false);
    request(0, 5, 7, 0, 0);
    assert(address == 7);
    request(0, 9, 1, 0, 0);
    assert(tud_mounted());
    request(0xa1, 1, 0x100, 0x400, 4);
    assert(!memcmp(ctrl, (uint8_t[]){0x80, 0xbb, 0, 0}, 4));
    request(0xa1, 2, 0x100, 0x400, 2);
    assert(ctrl[0] == 1 && !ctrl[1]);
    request(0xa1, 2, 0x100, 0x400, 14);
    assert(!memcmp(ctrl, (uint8_t[]){1, 0, 0x80, 0xbb, 0, 0, 0x80, 0xbb, 0, 0, 0, 0, 0, 0}, 14));
    request(1, 11, 1, 1, 0);
    assert(streaming && packets == 1);
#ifdef KOZA_USB_DUPLEX
    request(1, 11, 1, 2, 0);
    assert(out_buffer);
#endif
    for (unsigned i = 1; i <= 1001; ++i) {
#ifdef KOZA_USB_DUPLEX
        if (i <= 1000) {
            assert(out_buffer);
            for (int j = 0; j < 48; ++j) {
                const int16_t pair[] = {(int16_t)(2 * received + 3 * j), (int16_t)j};
                memcpy(out_buffer + 4 * j, pair, 4);
            }
            out_buffer = NULL;
            ++received;
            dcd_event_xfer_complete(0, 2, 192, XFER_RESULT_SUCCESS, true);
            tud_task_ext(0, false);
        }
#endif
        dcd_event_xfer_complete(0, 0x81, i <= 2 ? 0 : 96, XFER_RESULT_SUCCESS, true);
        tud_task_ext(0, false);
        assert(packets == i + 1);
    }
#ifdef KOZA_USB_DUPLEX
    assert(received == 1000 && !count);
    puts("PASS duplex FIFO layout and 1000 stereo OUT to mono IN packets");
#else
    puts("PASS UAC2 clock, alternate setting and 1000 PCM packets");
#endif
}
