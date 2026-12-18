// Simulate configuration, clock discovery and isochronous IN completions.
#include <assert.h>
#include <stdio.h>
#include "tusb.h"
#include "device/dcd.h"
#ifdef KOZA_SIM_STREAM
// A failed assertion stops the simulated CPU without pulling in host stdio.
#undef assert
#define assert(condition) ((condition) ? (void)0 : __builtin_trap())
#endif
#ifdef KOZA_USB_DUPLEX
#include "duplex.c"
#ifdef KOZA_USB_CAPTURE_STATS
void capture_report(uint32_t report[24]) {
    report[0] = 0x53415453;
    report[1] = capture_stats.supplied;
}
#endif
static uint8_t *out_buffer;
#ifndef KOZA_SIM_STREAM
static unsigned received;
#endif
#else
#include "tone.c"
#endif

static uint8_t ctrl[64], address;
#if defined(KOZA_USB_MIXER) || defined(KOZA_USB_SWITCH)
static uint8_t *control_out;
#endif
static unsigned length, packets;
#ifdef KOZA_USB_44100
static unsigned checked_frames;
#endif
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
#ifdef KOZA_USB_44100
#ifdef KOZA_USB_SWITCH
            if (clock_48k())
                assert(n == 96);
            else
#endif
                assert(n == ((packets - 2) % 10 == 9 ? 90 : 88));
            for (unsigned i = 0; i < n / 2; ++i) {
                int16_t sample;
                memcpy(&sample, data + 2 * i, 2);
                if (packets == 2)
                    assert(sample == 0);
                else {
                    assert(sample == (int)(checked_frames % 10000) + 1);
                    ++checked_frames;
                }
            }
#else
            assert(n == 96);
#ifdef KOZA_USB_CAPTURE_STATS
            uint32_t report[24];
            memcpy(report, data, sizeof report);
            assert(report[0] == 0x53415453 && report[1] == packets - 1);
            for (unsigned k = 2; k < 24; k++)
                assert(!report[k]);
#elif defined(KOZA_SIM_STREAM)
            uint16_t signature;
            memcpy(&signature, data, 2);
            assert(signature == BRIDGE_SIGNATURE);
#else
            for (int i = 0; i < 48; ++i) {
                int16_t sample;
                memcpy(&sample, data + 2 * i, 2);
#ifdef KOZA_USB_CAPTURE
                assert(sample == -(int)(packets - 2) - i - 1);
#elif defined(KOZA_USB_DUPLEX)
                assert(sample == (int)(packets - 2) + i);
#else
                assert(sample == (i <= 24 ? i - 12 : 36 - i) * 128);
#endif
            }
#endif
#endif
        }
        ++packets;
        return true;
    }
    assert(!pending && n <= sizeof ctrl);
#if defined(KOZA_USB_MIXER) || defined(KOZA_USB_SWITCH)
    if (ep == 0 && n)
        control_out = data;
    else
#endif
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
static void configure(bool capture) {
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
#ifdef KOZA_USB_44100
    const uint8_t rate[] = {0x44, 0xac, 0, 0};
#else
    const uint8_t rate[] = {0x80, 0xbb, 0, 0};
#endif
    assert(!memcmp(ctrl, rate, 4));
    request(0xa1, 2, 0x100, 0x400, 2);
#ifdef KOZA_USB_SWITCH
    assert(ctrl[0] == 2 && !ctrl[1]);
    request(0xa1, 2, 0x100, 0x400, 26);
    assert(!memcmp(ctrl + 2, rate, 4) && !memcmp(ctrl + 6, rate, 4));
    assert(!memcmp(ctrl + 14, (uint8_t[]){128, 187, 0, 0, 128, 187, 0, 0, 0, 0, 0, 0}, 12));
#else
    assert(ctrl[0] == 1 && !ctrl[1]);
    request(0xa1, 2, 0x100, 0x400, 14);
    assert(ctrl[0] == 1 && !ctrl[1] && !memcmp(ctrl + 2, rate, 4) && !memcmp(ctrl + 6, rate, 4));
    assert(!memcmp(ctrl + 10, (uint8_t[4]){0}, 4));
#endif
    if (capture) {
        request(1, 11, 1, 1, 0);
        assert(streaming && packets == 1);
    }
#ifdef KOZA_USB_DUPLEX
    request(1, 11, 1, 2, 0);
    assert(out_buffer);
#endif
}

#ifdef KOZA_SIM_STREAM
#ifdef KOZA_USB_MIXER
// Perform both stages of SET_CUR through the simulated controller, then read back.
void bridge_mixer(unsigned arg) {
    uint8_t selector = arg >> 16;
    uint8_t size = selector == 1 ? 1 : 2;
    uint8_t setup[] = {0x21, 1, 0, selector, 0, SPEAKER_UNIT, size, 0};
    control_out = NULL;
    dcd_event_setup_received(0, setup, true);
    tud_task_ext(0, false);
    assert(pending && length == size && control_out);
    control_out[0] = arg;
    if (size == 2)
        control_out[1] = arg >> 8;
    pending = false;
    dcd_event_xfer_complete(0, 0, size, XFER_RESULT_SUCCESS, true);
    tud_task_ext(0, false);
    assert(pending && !length);
    pending = false;
    dcd_event_xfer_complete(0, 0x80, 0, XFER_RESULT_SUCCESS, true);
    tud_task_ext(0, false);
    request(0xa1, 1, selector << 8, SPEAKER_UNIT << 8, size);
    assert(ctrl[0] == (uint8_t)arg && (size == 1 || ctrl[1] == (uint8_t)(arg >> 8)));
}
void bridge_ranges(void) {
    request(0xa1, 2, 0x200, SPEAKER_UNIT << 8, 2);
    assert(ctrl[0] == 1 && !ctrl[1]);
    request(0xa1, 2, 0x200, SPEAKER_UNIT << 8, 8);
    assert(!memcmp(ctrl, (uint8_t[]){1, 0, 0, 196, 0, 0, 0, 1}, 8));
    uint8_t data[] = {0, 1};
    tusb_control_request_t r = {.bmRequestType = 0x21,
                                .bRequest = 1,
                                .wValue = 0x200,
                                .wIndex = SPEAKER_UNIT << 8,
                                .wLength = 2};
    assert(!tud_audio_set_req_entity_cb(0, &r, data));
    data[1] = 195;
    assert(!tud_audio_set_req_entity_cb(0, &r, data));
    data[1] = 0;
    r.wLength = 1;
    assert(!tud_audio_set_req_entity_cb(0, &r, data));
    r.wValue = 0x100;
    data[0] = 2;
    assert(!tud_audio_set_req_entity_cb(0, &r, data));
}
#endif
void bridge_init(void) {
    configure(true);
}

void bridge_playback_init(void) {
    configure(false);
    assert(!streaming && !packets);
}

void bridge_feed(const uint8_t *data) {
    assert(out_buffer);
    const uint16_t bytes = data ? 192 : 188;
    if (data)
        memcpy(out_buffer, data, bytes);
    else
        memset(out_buffer, 0, bytes);
    out_buffer = NULL;
    dcd_event_xfer_complete(0, 2, bytes, XFER_RESULT_SUCCESS, true);
    tud_task_ext(0, false);
    assert(out_buffer);
    if (!streaming) {
        assert(!packets);
        return;
    }
    const unsigned before = packets;
    dcd_event_xfer_complete(0, 0x81, before <= 2 ? 0 : 96, XFER_RESULT_SUCCESS, true);
    tud_task_ext(0, false);
    assert(packets == before + 1);
}

void bridge_close(void) {
    request(1, 11, 0, 2, 0);
    out_buffer = NULL; // The mock controller releases the disabled OUT endpoint.
}

void bridge_reopen(void) {
    assert(!out_buffer);
    request(1, 11, 1, 2, 0);
    assert(out_buffer);
}
#elif defined(KOZA_USB_SWITCH)
static void set_clock(unsigned hz) {
    uint8_t setup[] = {0x21, 1, 0, 1, 0, 4, 4, 0};
    control_out = NULL;
    dcd_event_setup_received(0, setup, true);
    tud_task_ext(0, false);
    assert(pending && length == 4 && control_out);
    memcpy(control_out, &hz, 4);
    pending = false;
    dcd_event_xfer_complete(0, 0, 4, XFER_RESULT_SUCCESS, true);
    tud_task_ext(0, false);
    assert(pending && !length);
    pending = false;
    dcd_event_xfer_complete(0, 0x80, 0, XFER_RESULT_SUCCESS, true);
    tud_task_ext(0, false);
    request(0xa1, 1, 0x100, 0x400, 4);
    assert(!memcmp(ctrl, &hz, 4));
}
int main(void) {
    configure(true);
    tusb_control_request_t r = {
        .bmRequestType = 0x21, .bRequest = 1, .wIndex = 0x400, .wValue = 0x100, .wLength = 4};
    for (unsigned round = 0; round < 4; round++) {
        unsigned hz = round % 2 ? 44100 : 48000;
        assert(!tud_audio_set_req_entity_cb(0, &r, (uint8_t *)&hz));
        request(1, 11, 0, 1, 0);
        assert(!tud_audio_set_req_entity_cb(0, &r, (uint8_t *)&hz));
        request(1, 11, 0, 2, 0);
        out_buffer = NULL;
        unsigned invalid = 32000;
        assert(!tud_audio_set_req_entity_cb(0, &r, (uint8_t *)&invalid));
        set_clock(hz);
        checked_frames = packets = 0;
        request(1, 11, 1, 1, 0);
        request(1, 11, 1, 2, 0);
        unsigned source = 0;
        for (unsigned i = 0; i < 1002; i++) {
            if (i < 1000) {
                unsigned n = hz == 48000 ? 48 : 44 + (i % 10 == 9);
                assert(out_buffer);
                for (unsigned j = 0; j < n; j++) {
                    int16_t x = (int16_t)(source++ % 10000 + 1);
                    memcpy(out_buffer + 4 * j, (int16_t[]){x, -x}, 4);
                }
                out_buffer = NULL;
                dcd_event_xfer_complete(0, 2, 4 * n, XFER_RESULT_SUCCESS, true);
                tud_task_ext(0, false);
            }
            unsigned bytes = hz == 48000 ? 96 : ((i - 2) % 10 == 9 ? 90 : 88);
            dcd_event_xfer_complete(0, 0x81, i < 2 ? 0 : bytes, XFER_RESULT_SUCCESS, true);
            tud_task_ext(0, false);
        }
        assert(checked_frames == hz && source == hz && !count);
    }
    puts("PASS UAC2 SET_CUR four rate switches without reset");
}
#elif defined(KOZA_USB_44100) && defined(KOZA_USB_CAPTURE)
static unsigned played;
void playback_packet(const int16_t *stereo, unsigned frames) {
    assert(stereo && (frames == 44 || frames == 45));
    for (unsigned j = 0; j < frames; ++j) {
        int value = (int)(played++ % 8000) + 2;
        assert(stereo[2 * j] == value && stereo[2 * j + 1] == -value);
    }
}
int main(void) {
    configure(true);
    for (unsigned offset = 0; offset < 10; ++offset) {
        unsigned supplied = 0, generated = 0;
        played = checked_frames = 0;
        for (unsigned i = 0; i < 1002; ++i) {
            if (i < 1000) {
                unsigned frames = 44 + ((i + offset) % 10 == 9);
                assert(out_buffer);
                for (unsigned j = 0; j < frames; ++j) {
                    int16_t x = (int16_t)(generated++ % 8000 + 2);
                    int16_t pair[] = {x, (int16_t)-x};
                    memcpy(out_buffer + 4 * j, pair, 4);
                }
                out_buffer = NULL;
                dcd_event_xfer_complete(0, 2, 4 * frames, XFER_RESULT_SUCCESS, true);
                tud_task_ext(0, false);
            }
            if (supplied < 44100 && capture_ready()) {
                int16_t samples[48];
                for (unsigned j = 0; j < 48; ++j)
                    samples[j] = (int16_t)(supplied++ % 10000 + 1);
                assert(capture_submit(samples));
            }
            dcd_event_xfer_complete(0, 0x81, i < 2 ? 0 : ((i - 2) % 10 == 9 ? 90 : 88),
                                    XFER_RESULT_SUCCESS, true);
            tud_task_ext(0, false);
        }
        assert(played == 44100 && checked_frames == 44100 && supplied == checked_frames + count);
        request(1, 11, 0, 1, 0);
        assert(!capture_ready() && !count);
        packets = 0;
        request(1, 11, 1, 1, 0);
        assert(!phase && !primed);
    }
    puts("PASS independent 44.1 kHz PCM streams, ten phases and IN restarts");
}
#elif defined(KOZA_USB_44100)
int main(void) {
    configure(true);
    for (unsigned offset = 0; offset < 10; ++offset) {
        unsigned produced = 0;
        checked_frames = 0;
        for (unsigned i = 0; i < 1002; ++i) {
            if (i < 1000) {
                unsigned frames = 44 + ((i + offset) % 10 == 9);
                assert(out_buffer);
                for (unsigned j = 0; j < frames; ++j) {
                    int16_t x = (int16_t)(produced++ % 10000 + 1);
                    int16_t pair[] = {x, (int16_t)-x};
                    memcpy(out_buffer + 4 * j, pair, 4);
                }
                out_buffer = NULL;
                dcd_event_xfer_complete(0, 2, 4 * frames, XFER_RESULT_SUCCESS, true);
                tud_task_ext(0, false);
            }
            dcd_event_xfer_complete(0, 0x81, i < 2 ? 0 : ((i - 2) % 10 == 9 ? 90 : 88),
                                    XFER_RESULT_SUCCESS, true);
            tud_task_ext(0, false);
            assert(packets == i + 2);
        }
        assert(produced == 44100 && checked_frames == produced && !count);
        request(1, 11, 0, 1, 0);
        packets = 0;
        request(1, 11, 1, 1, 0);
        assert(!phase && !primed);
    }
    puts("PASS 44.1 kHz duplex, all ten OUT phases and IN restarts");
}
#else
int main(void) {
    configure(true);
    for (unsigned i = 1; i <= 1001; ++i) {
#ifdef KOZA_USB_DUPLEX
        if (i <= 1000) {
            assert(out_buffer);
            for (int j = 0; j < 48; ++j) {
                const int16_t pair[] = {(int16_t)(2 * received + 3 * j), (int16_t)j};
                memcpy(out_buffer + 4 * j, pair, 4);
            }
            out_buffer = NULL;
#ifdef KOZA_USB_CAPTURE
            int16_t block[48];
            for (int j = 0; j < 48; ++j)
                block[j] = -(int)received - j - 1;
            assert(capture_submit(block));
            memset(block, 0, sizeof block);
#endif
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
#ifdef KOZA_USB_CAPTURE
    int16_t block[48] = {1};
#ifdef KOZA_USB_CAPTURE_STATS
    assert(capture_stats.supplied == 1000 && capture_stats.starved == 1);
#endif
    uint32_t session = capture_session();
    assert(session && capture_ready() && !capture_submit(NULL));
    for (unsigned i = 0; i < 3; ++i)
        assert(capture_submit(block));
    assert(!capture_ready() && !capture_submit(block));
    request(1, 11, 0, 2, 0);
    assert(count == 3);
    request(1, 11, 0, 1, 0);
    assert(!count && !capture_ready() && !capture_submit(block));
    assert(!capture_session());
    packets = 0; // Each alternate setting starts with empty transfers.
    request(1, 11, 1, 1, 0);
    assert(capture_session() && capture_session() != session && capture_ready());
    request(1, 11, 0, 1, 0);
    puts("PASS independent mono capture, 1000 USB packets, overflow and close");
#else
    puts("PASS duplex FIFO layout and 1000 stereo OUT to mono IN packets");
#endif
#else
    puts("PASS UAC2 clock, alternate setting and 1000 PCM packets");
#endif
}
#endif
