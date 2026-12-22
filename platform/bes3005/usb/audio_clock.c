#include "tusb.h"
#include "speaker.h"

enum { CLOCK_ID = 4, RATE = 48000 };

bool tud_audio_get_req_entity_cb(uint8_t port, const tusb_control_request_t *r) {
    static uint32_t rate = RATE;
    static uint8_t range[] = {1, 0, U32_TO_U8S_LE(RATE), U32_TO_U8S_LE(RATE), 0, 0, 0, 0};
    if (r->wIndex == SPEAKER_UNIT << 8 || r->wIndex == MIC_UNIT << 8)
        return speaker_get(port, r);
    if (port || r->bmRequestType != 0xa1 || r->wIndex != (CLOCK_ID << 8) || r->wValue != 0x100 ||
        !r->wLength)
        return false;
    if (r->bRequest == 1)
        return tud_control_xfer(port, r, &rate, sizeof rate);
    if (r->bRequest == 2)
        return tud_control_xfer(port, r, range, sizeof range);
    return false;
}
