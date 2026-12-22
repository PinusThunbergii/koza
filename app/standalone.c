// The start from flash: watchdog, attempt bit and the diagnostic trail
// (docs/standalone-boot.md). Built only with KOZA_STANDALONE.
#include "standalone.h"
#ifdef KOZA_STANDALONE
#include "../platform/bes3005/boot/boot.h"
#include "../platform/bes3005/boot/cold.h"
#include "../platform/bes3005/engine.h"
#include "../platform/bes3005/ispi.h"
#include "../platform/bes3005/memory_map.h"
#include "../platform/bes3005/usb/headset.h"
#include "../platform/bes3005/usb/port.h"

// Started by the flash switch: keep its watchdog fed, and once the host has
// configured the device and the engine has run cleanly for HEALTHY_MS, clear
// the attempt bit so the next power-up starts Koza again. Not healthy by
// HEALTHY_BY_MS, for example because USB never came up after a cold start,
// stop feeding: the watchdog reset then starts the stock firmware.
enum { HEALTHY_MS = 3000, HEALTHY_BY_MS = 10000 };
void standalone_tick(uint32_t began, bool audio) {
    static bool healthy;
    if (!healthy && audio && !engine_status() && port_mounted() &&
        port_ms() - began >= HEALTHY_MS) {
        boot_mode_change(0, BOOT_ATTEMPT);
        healthy = true;
    }
    if (healthy || port_ms() < HEALTHY_BY_MS)
        watchdog_feed();
}
// Diagnostic trail for starts without the bench: the stage reached, then at
// the end the whole report, in RAM that the next start leaves alone (the
// stock firmware keeps 0x20026400-0x20026f1f on T1); the bench reads it from its loader.
#define TRAIL ((volatile uint32_t *)MEM_KOZA_TRAIL)
enum { TRAIL_MAGIC = 0x4b5a4b31u }; // "1KZK"
// Words 0-1 the stage, 2-21 the report, 22-164 the snapshot, 165-168 the cold start.
_Static_assert(2 + sizeof koza_report / 4 <= 22, "the report overruns the trail snapshot");
_Static_assert(169 <= MEM_KOZA_TRAIL_WORDS, "the trail overruns its area");
void standalone_stage(uint32_t n) {
    TRAIL[0] = TRAIL_MAGIC;
    TRAIL[1] = n;
}
static void trail_report(void) {
    const volatile uint32_t *r = (const volatile uint32_t *)&koza_report;
    for (unsigned i = 0; i < sizeof koza_report / 4; i++)
        TRAIL[2 + i] = r[i];
}
// At entry, to compare the state the update loader leaves with the bench
// loader's: the ISPI controller, then through it the USB PHY, the PMU and both
// analog pages (16-bit words packed in pairs), the USB core and the CMU.
static uint32_t probe_failed;
static uint16_t probe_read(uint8_t reg) {
    uint16_t v = 0;
    if (!ispi_read(reg, &v))
        probe_failed++;
    return v;
}
static unsigned probe_regs(unsigned at, enum ispi_device device, uint8_t first, unsigned count) {
    if (!ispi_select(device))
        probe_failed += 0x10000u;
    for (unsigned i = 0; i < count; i += 2) {
        const uint32_t lo = probe_read((uint8_t)(first + i));
        TRAIL[at++] = lo | (uint32_t)probe_read((uint8_t)(first + i + 1)) << 16;
    }
    return at;
}
static void snapshot(void) {
    static const uint8_t raw[] = {0, 1, 3, 4, 5, 6, 7, 9};
    for (unsigned i = 0; i < sizeof raw; i++)
        TRAIL[22 + i] = ispi_raw(raw[i]);
    probe_failed = ispi_setup() ? 0 : 0x1000000u;
    unsigned at = probe_regs(33, ISPI_PHY, 0x00, 36);
    at = probe_regs(at, ISPI_PMU, 0x00, 64);
    if (!ispi_select(ISPI_ANALOG) || !ispi_write(0x60, 0xa000))
        probe_failed += 0x100000u;
    at = probe_regs(at, ISPI_ANALOG, 0x61, 48);
    if (!ispi_write(0x60, 0xa010))
        probe_failed += 0x100000u;
    at = probe_regs(at, ISPI_ANALOG, 0x61, 48);
    if (!ispi_write(0x60, 0xa000) || !ispi_select(ISPI_PHY))
        probe_failed += 0x100000u;
    static const uint16_t usb[] = {0x000, 0x008, 0x00c, 0x010, 0x040, 0x044,
                                   0x048, 0x04c, 0x800, 0x804, 0x808, 0xe00};
    for (unsigned i = 0; i < sizeof usb / sizeof usb[0]; i++)
        TRAIL[at++] = *(volatile const uint32_t *)(0x40180000u + usb[i]);
    for (unsigned i = 0x58 / 4; i <= 0xac / 4; i++)
        TRAIL[at++] = *(volatile const uint32_t *)(0x40000000u + 4 * i);
    TRAIL[32] = probe_failed;
    TRAIL[30] = timer0_sample();
    TRAIL[31] = timer0_sample();
}
// Word 165
// of the trail: bit 0 the clocks were set up, bit 1 the PHY is ok, bit 2 the
// analog words were written; words 166-168 the PMU, page 1 and page 0 words
// that read back wrong.
static void cold_start(void) {
    snapshot();
    const bool clocks = cold_clocks();
    const bool phy = cold_phy();
    uint32_t bad[3];
    const bool analog = cold_analog(bad);
    TRAIL[165] = (uint32_t)clocks | (uint32_t)phy << 1 | (uint32_t)analog << 2;
    for (unsigned i = 0; i < 3; i++)
        TRAIL[166 + i] = bad[i];
}

void standalone_begin(void) {
#ifdef KOZA_STANDALONE_ARM
    // RAM test of the standalone build: arm what the flash switch would.
    boot_mode_change(BOOT_ATTEMPT, 0);
    watchdog_start();
#endif
    cold_start();
}

void standalone_end(void) {
    standalone_stage(6);
    trail_report();
    boot_mode_change(BOOT_ATTEMPT, 0);
    chip_reset();
}
#endif
