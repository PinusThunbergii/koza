#ifndef KOZA_ISPI_H
#define KOZA_ISPI_H
// Internal SPI to the PMU, analog codec and USB PHY register files.
// Facts: docs/codec-interface.md section 1. Polling only, bounded waits.
#include <stdbool.h>
#include <stdint.h>

enum ispi_device { ISPI_PMU = 0x20a, ISPI_ANALOG = 0x28a, ISPI_PHY = 0x30a };

// Check the loader state, drain the stale response and verify the PHY bus.
bool ispi_begin(void);
// Select a device. The loader expects ISPI_PHY on return.
bool ispi_select(enum ispi_device device);
bool ispi_read(uint8_t reg, uint16_t *value);
bool ispi_write(uint8_t reg, uint16_t value);
// Discard stale responses. Required before a device or page change.
bool ispi_drain(void);
// Read the two PHY identity registers on ISPI_PHY: the full-speed values the
// loader leaves, or those of the high-speed PHY open after ispi_phy_hs(true).
bool ispi_phy_check(void);
void ispi_phy_hs(bool on);
// Put the controller in the frame format the loader leaves (CR0, prescale,
// no interrupts or DMA) and select ISPI_PHY; for starts without a loader.
bool ispi_setup(void);
// One controller register by word index, for diagnostics; DR reads as 0.
uint32_t ispi_raw(unsigned index);
#endif
