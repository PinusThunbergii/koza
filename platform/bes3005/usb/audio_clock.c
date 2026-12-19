#include "tusb.h"
#ifdef KOZA_USB_MIXER
#include "speaker.h"
#endif

#ifdef KOZA_USB_44100
#if !defined(KOZA_USB_DUPLEX) || defined(KOZA_USB_BRIDGE)
#error The 44.1 kHz profile requires duplex endpoints
#endif
#if defined(KOZA_USB_CAPTURE) && (!defined(KOZA_USB_CAPTURE_HW_RATE) || !defined(KOZA_TX_44100) || \
                                  defined(KOZA_USB_CAPTURE_STATS))
#error Use matched hardware rates and variable length PCM for 44.1 kHz capture
#endif
enum { CLOCK_ID = 4, RATE = 44100 };
#else
enum { CLOCK_ID = 4, RATE = 48000 };
#endif

#ifdef KOZA_USB_SWITCH
#if !defined(KOZA_USB_44100) || defined(KOZA_USB_CAPTURE) || defined(KOZA_USB_MIXER)
#error Select the variable packet loopback profile for clock switching
#endif
static uint32_t rate = RATE;
static unsigned streams;
void clock_stream(unsigned interface, bool active) {
    if (interface == 1 || interface == 2) {
        unsigned bit = 1u << interface;
        streams = active ? streams | bit : streams & ~bit;
    }
}
bool clock_48k(void) {
    return rate == 48000;
}
bool tud_audio_set_req_entity_cb(uint8_t port, const tusb_control_request_t *r, uint8_t *data) {
    if (port || !data || r->bmRequestType != 0x21 || r->bRequest != 1 ||
        r->wIndex != (CLOCK_ID << 8) || r->wValue != 0x100 || r->wLength != 4)
        return false;
    uint32_t hz = (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 |
                  (uint32_t)data[3] << 24;
    if ((hz != 44100 && hz != 48000) || (streams && rate != hz))
        return false;
    rate = hz;
    return true;
}
#endif
bool tud_audio_get_req_entity_cb(uint8_t port, const tusb_control_request_t *r) {
#ifdef KOZA_USB_SWITCH
    static uint8_t range[] = {2, 0, U32_TO_U8S_LE(44100), U32_TO_U8S_LE(44100), 0, 0,
                              0, 0, U32_TO_U8S_LE(48000), U32_TO_U8S_LE(48000), 0, 0,
                              0, 0};
#else
    static uint32_t rate = RATE;
    static uint8_t range[] = {1, 0, U32_TO_U8S_LE(RATE), U32_TO_U8S_LE(RATE), 0, 0, 0, 0};
#endif
#ifdef KOZA_USB_MIXER
    if (r->wIndex == SPEAKER_UNIT << 8 || r->wIndex == MIC_UNIT << 8)
        return speaker_get(port, r);
#endif
    if (port || r->bmRequestType != 0xa1 || r->wIndex != (CLOCK_ID << 8) || r->wValue != 0x100 ||
        !r->wLength)
        return false;
    if (r->bRequest == 1)
        return tud_control_xfer(port, r, &rate, sizeof rate);
    if (r->bRequest == 2)
        return tud_control_xfer(port, r, range, sizeof range);
    return false;
}
