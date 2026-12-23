// The two UAC2 clock sources: playback (programmable, 44.1 to 384 kHz) and
// the microphone (fixed 48 kHz).
#include "tusb.h"
#include "headset.h"
#include "speaker.h"

enum { CLOCK_ID = 4, MIC_CLOCK_ID = 9, MIC_RATE = 48000, FREQUENCY = 0x100, CUR = 1, RANGE = 2 };
#define KOZA_RATE(hz) U32_TO_U8S_LE(hz), U32_TO_U8S_LE(hz), U32_TO_U8S_LE(0)
static const uint8_t play_range[] = {
    8,
    0,
    KOZA_RATE(44100),
    KOZA_RATE(48000),
    KOZA_RATE(88200),
    KOZA_RATE(96000),
    KOZA_RATE(176400),
    KOZA_RATE(192000),
    KOZA_RATE(352800),
    KOZA_RATE(384000),
};
static const uint8_t mic_range[] = {1, 0, KOZA_RATE(MIC_RATE)};

bool tud_audio_get_req_entity_cb(uint8_t port, const tusb_control_request_t *r) {
    static uint32_t rate;
    if (r->wIndex == SPEAKER_UNIT << 8 || r->wIndex == MIC_UNIT << 8)
        return speaker_get(port, r);
    const bool play = r->wIndex == CLOCK_ID << 8;
    if (port || r->bmRequestType != 0xa1 || (!play && r->wIndex != MIC_CLOCK_ID << 8) ||
        r->wValue != FREQUENCY || !r->wLength)
        return false;
    if (r->bRequest == CUR) {
        rate = play ? headset_play_hz() : MIC_RATE;
        return tud_control_xfer(port, r, &rate, sizeof rate);
    }
    if (r->bRequest == RANGE)
        return play ? tud_control_xfer(port, r, (void *)(uintptr_t)play_range, sizeof play_range)
                    : tud_control_xfer(port, r, (void *)(uintptr_t)mic_range, sizeof mic_range);
    return false;
}

// SET_CUR of the playback clock, from speaker.c's entity request callback.
// The playback clock follows the host; the microphone clock takes only its
// one rate (the host sets it before it starts a recording).
bool clock_set(const tusb_control_request_t *r, const uint8_t *value) {
    const bool play = r->wIndex == CLOCK_ID << 8;
    if ((!play && r->wIndex != MIC_CLOCK_ID << 8) || r->wValue != FREQUENCY || r->bRequest != CUR ||
        r->wLength != 4)
        return false;
    const uint32_t hz = (uint32_t)value[0] | (uint32_t)value[1] << 8 | (uint32_t)value[2] << 16 |
                        (uint32_t)value[3] << 24;
    return play ? headset_play_rate(hz) : hz == MIC_RATE;
}
