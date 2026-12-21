// UAC2 playback master. The USB polling loop owns the control state.
#include "speaker.h"
#ifdef KOZA_USB_HEADSET
#include "../../../core/mic_pcm.h"
#include "capture.h"
#include "headset.h"
#else
#include "bridge.h"
#endif

// Volume in whole dB: the speaker from -60 to 0, the microphone from -60 to
// +20. The microphone's 0 dB is the plain capture level the stock firmware
// gives at full volume; +20 dB is headroom above it.
enum { MUTE = 0x100, VOLUME = 0x200, CUR = 1, RANGE = 2, MAX_ATTENUATION = 60, MIC_MAX = 20 };
// The headset's playback starts unmuted at 0 dB: a host that keeps its own
// volume, like Android, never sets it (Linux sets it at once). The bridge's
// starts muted until the host sets it. The microphone starts at 0 dB.
struct unit {
    uint8_t id, muted;
    int8_t db, max;
};
#ifdef KOZA_USB_HEADSET
static struct unit units[] = {{SPEAKER_UNIT, 0, 0, 0}, {MIC_UNIT, 0, 0, MIC_MAX}};
#else
static struct unit units[] = {{SPEAKER_UNIT, 1, 0, 0}, {MIC_UNIT, 0, 0, MIC_MAX}};
#endif

static struct unit *unit_for(uint16_t index) {
    for (unsigned i = 0; i < sizeof units / sizeof units[0]; i++)
        if (index == units[i].id << 8)
            return &units[i];
    return NULL;
}

// round(32768 * 10^(-dB/20)), indexed by whole dB of attenuation. The
// microphone reaches 20 dB further down the table than the speaker.
static const uint16_t gain[] = {
    32768, 29205, 26029, 23198, 20675, 18427, 16423, 14637, 13045, 11627, 10362, 9235, 8231, 7336,
    6538,  5827,  5193,  4629,  4125,  3677,  3277,  2920,  2603,  2320,  2068,  1843, 1642, 1464,
    1305,  1163,  1036,  924,   823,   734,   654,   583,   519,   463,   413,   368,  328,  292,
    260,   232,   207,   184,   164,   146,   130,   116,   104,   92,    82,    73,   65,   58,
    52,    46,    41,    37,    33,    29,    26,    23,    21,    18,    16,    15,   13,   12,
    10,    9,     8,     7,     7,     6,     5,     5,     4,     4,     3};
_Static_assert(sizeof gain / sizeof gain[0] == MIC_MAX + MAX_ATTENUATION + 1, "gain steps");

void speaker_apply(void) {
    const struct unit *u = &units[0];
#ifdef KOZA_USB_HEADSET
    headset_volume(u->muted ? 0 : gain[-u->db]);
#else
    bridge_gain(u->muted ? 0 : gain[-u->db]);
#endif
}

void mic_apply(void) {
#ifdef KOZA_USB_HEADSET
    const struct unit *u = &units[1];
    // mic_pcm_gain's full scale is MIC_PCM_TOP, the +20 dB end of the range.
    capture_gain(u->muted ? 0 : mic_pcm_gain(gain[MIC_MAX - u->db]));
#endif
}

bool speaker_get(uint8_t port, const tusb_control_request_t *r) {
    static uint8_t range[] = {1, 0, 0, 256 - MAX_ATTENUATION, 0, 0, 0, 1};
    static uint8_t current[2];
    struct unit *u = unit_for(r->wIndex);
    if (port || r->bmRequestType != 0xa1 || !u || !r->wLength)
        return false;
    range[5] = (uint8_t)u->max;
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
    current[1] = (uint8_t)u->db;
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
        const int8_t db = (int8_t)value[1];
        if (db < -MAX_ATTENUATION || db > u->max)
            return false;
        u->db = db;
    } else {
        return false;
    }
    if (u->id == MIC_UNIT)
        mic_apply();
    else
        speaker_apply();
    return true;
}
