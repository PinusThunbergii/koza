// USB stand-ins for sim/headset.py. Not part of any T1 image.
#include "../platform/bes3005/usb/capture.h"
#include "../platform/bes3005/usb/headset.h"
#include "../platform/bes3005/usb/port.h"
#include "../platform/bes3005/usb/update.h"

static uint32_t start;
uint32_t sim_connects, sim_disconnects, sim_tasks, sim_blocks;
// A host volume request: at task sim_volume_at, set sim_volume_q15. A host
// transparency request: at task sim_level_at, set sim_level.
uint32_t sim_volume_at, sim_volume_q15, sim_level_at, sim_level;
// A host noise mode request (HID report 6): at task sim_noise_at, set sim_noise.
uint32_t sim_noise_at, sim_noise;

static uint32_t ticks(void) {
    return *(volatile const uint32_t *)0x40004004u;
}

void port_begin(void) {
    start = ticks();
}

uint32_t port_ms(void) {
    return (start - ticks()) / 16u;
}

// dcd_init keeps the bus detached for 4000 ticks (250 ms) before connecting.
bool port_start(void) {
    const uint32_t detached = ticks();
    while (detached - ticks() < 4000u) {
    }
    return true;
}

// The host's requests, which on T1 arrive through the USB interrupt, come
// here between the loop's passes: the loop calls update_poll on every pass.
static void host_requests(void) {
    if (++sim_tasks == sim_volume_at)
        headset_volume(sim_volume_q15);
    if (sim_tasks == sim_level_at)
        headset_set_transparency(sim_level);
    if (sim_tasks == sim_noise_at)
        headset_set_noise(sim_noise);
}

void port_end(void) {
}

// The real speaker control is TinyUSB code; the sim sets the volume itself.
void speaker_apply(void) {
}

void port_connect(bool on) {
    if (on)
        ++sim_connects;
    else
        ++sim_disconnects;
}

// Cleared by a scenario whose host never configures the device.
uint32_t sim_mounted = 1;
bool port_mounted(void) {
    return sim_mounted;
}

// The host keeps the IN stream open for the whole session.
uint32_t capture_session(void) {
    return 1;
}

bool capture_ready(void) {
    return true;
}

bool capture_submit(const int16_t samples[48]) {
    (void)samples;
    ++sim_blocks;
    return true;
}

// Media-key reports as the host would receive them; every other call is
// refused, as when the previous report is still in flight.
uint16_t sim_media[8];
uint32_t sim_media_count, sim_media_calls;

bool headset_media_send(uint16_t usage) {
    if (++sim_media_calls % 2 || sim_media_count == 8)
        return false;
    sim_media[sim_media_count++] = usage;
    return true;
}

// The preset a long hold selects; the sim reads it back.
uint32_t sim_eq;
void headset_set_eq(uint32_t preset) {
    if (preset < HEADSET_PRESETS)
        sim_eq = preset;
}

uint32_t headset_eq(void) {
    return sim_eq;
}

// The flash update report (update.h) needs the USB stack, which the
// simulation leaves out: no update ever arrives.
void update_poll(void) {
    host_requests();
}
bool update_active(void) {
    return false;
}
bool update_holding(void) {
    return false;
}
bool update_reset_asked(void) {
    return false;
}
void update_reset(void) {
    for (;;) {
    }
}
