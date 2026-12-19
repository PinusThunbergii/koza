// UAC2 playback master. The USB polling loop owns the control state.
#include "speaker.h"
#ifdef KOZA_USB_HEADSET
#include "../../../core/mic_pcm.h"
#include "capture.h"
#include "headset.h"
#else
#include "bridge.h"
#endif

enum { MUTE = 0x100, VOLUME = 0x200, CUR = 1, RANGE = 2, MAX_ATTENUATION = 60 };
// Playback starts muted until the host sets it; the microphone starts at full
// volume, as the stock firmware's does.
struct unit {
    uint8_t id, muted, attenuation;
};
static struct unit units[] = {{SPEAKER_UNIT, 1, 0}, {MIC_UNIT, 0, 0}};

static struct unit *unit_for(uint16_t index) {
    for (unsigned i = 0; i < sizeof units / sizeof units[0]; i++)
        if (index == units[i].id << 8)
            return &units[i];
    return NULL;
}

// round(32768 * 10^(-dB/20)), indexed by whole dB of attenuation.
static const uint16_t gain[] = {
    32768, 29205, 26029, 23198, 20675, 18427, 16423, 14637, 13045, 11627, 10362, 9235, 8231,
    7336,  6538,  5827,  5193,  4629,  4125,  3677,  3277,  2920,  2603,  2320,  2068, 1843,
    1642,  1464,  1305,  1163,  1036,  924,   823,   734,   654,   583,   519,   463,  413,
    368,   328,   292,   260,   232,   207,   184,   164,   146,   130,   116,   104,  92,
    82,    73,    65,    58,    52,    46,    41,    37,    33};
_Static_assert(sizeof gain / sizeof gain[0] == MAX_ATTENUATION + 1, "gain steps");

void speaker_apply(void) {
    const struct unit *u = &units[0];
#ifdef KOZA_USB_HEADSET
    headset_volume(u->muted ? 0 : gain[u->attenuation]);
#else
    bridge_gain(u->muted ? 0 : gain[u->attenuation]);
#endif
}

void mic_apply(void) {
#ifdef KOZA_USB_HEADSET
    const struct unit *u = &units[1];
    capture_gain(u->muted ? 0 : mic_pcm_gain(gain[u->attenuation]));
#endif
}

bool speaker_get(uint8_t port, const tusb_control_request_t *r) {
    static uint8_t range[] = {1, 0, 0, 256 - MAX_ATTENUATION, 0, 0, 0, 1};
    static uint8_t current[2];
    struct unit *u = unit_for(r->wIndex);
    if (port || r->bmRequestType != 0xa1 || !u || !r->wLength)
        return false;
#ifndef KOZA_USB_HEADSET
    if (u->id == MIC_UNIT)
        return false;
#endif
    if (r->wValue == MUTE && r->bRequest == CUR)
        return tud_control_xfer(port, r, &u->muted, 1);
    if (r->wValue != VOLUME)
        return false;
    if (r->bRequest == RANGE)
        return tud_control_xfer(port, r, range, sizeof range);
    if (r->bRequest != CUR)
        return false;
    current[1] = (uint8_t)(0u - u->attenuation);
    return tud_control_xfer(port, r, current, sizeof current);
}

bool tud_audio_set_req_entity_cb(uint8_t port, const tusb_control_request_t *r, uint8_t *value) {
    struct unit *u = unit_for(r->wIndex);
    if (port || r->bmRequestType != 0x21 || !u || r->bRequest != CUR || !value)
        return false;
#ifndef KOZA_USB_HEADSET
    if (u->id == MIC_UNIT)
        return false;
#endif
    if (r->wValue == MUTE && r->wLength == 1 && value[0] <= 1) {
        u->muted = value[0];
    } else if (r->wValue == VOLUME && r->wLength == 2 && !value[0]) {
        uint8_t db = (uint8_t)(0u - value[1]);
        if (db > MAX_ATTENUATION)
            return false;
        u->attenuation = db;
    } else {
        return false;
    }
    if (u->id == MIC_UNIT)
        mic_apply();
    else
        speaker_apply();
    return true;
}
