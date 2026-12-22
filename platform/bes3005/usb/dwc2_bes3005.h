#ifndef KOZA_DWC2_BES3005_H
#define KOZA_DWC2_BES3005_H

// The T1 USB controller for TinyUSB's DWC2 driver, included by its
// dwc2_common.h (third_party/tinyusb-patches/0001). Identity and FIFO depth as read on T1.
#define DWC2_EP_MAX TUP_DCD_ENDPOINT_MAX
#include "../regs.h"
void koza_duplex_fifo_init(void);
#ifdef KOZA_USB_HOST_TEST
static dwc2_regs_t fixture;
#define KOZA_DWC2_BASE ((uintptr_t)&fixture)
#else
#define KOZA_DWC2_BASE BES_USB
#endif
static const dwc2_controller_t _dwc2_controller[] = {{
    .reg_base = KOZA_DWC2_BASE,
    .irqnum = UINT32_MAX,
    .ep_count = DWC2_EP_MAX,
    .ep_in_count = 5,
    .otg_dfifo_depth = 968,
}};

// Hooks of the stock driver. Koza replaces its dcd_init (port.c), so the
// clock and PHY hooks are never called and stay undefined; the interrupt
// hooks are in port.c, where the main loop polls the controller instead.
void dwc2_clock_init(uint8_t rhport, tusb_role_t role);
void dwc2_phy_init(dwc2_regs_t *regs, uint8_t type);
void dwc2_phy_update(dwc2_regs_t *regs, uint8_t type);
void dwc2_phy_deinit(dwc2_regs_t *regs, uint8_t type);
void dwc2_dcd_int_enable(uint8_t rhport);
void dwc2_dcd_int_disable(uint8_t rhport);
void dwc2_remote_wakeup_delay(void);
#endif
