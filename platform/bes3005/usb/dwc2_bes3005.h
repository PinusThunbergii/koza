#ifndef KOZA_DWC2_BES3005_H
#define KOZA_DWC2_BES3005_H

// USB-02/03. Build-only profile. Reserve the entire observed top region.
#define DWC2_EP_MAX TUP_DCD_ENDPOINT_MAX
#ifdef KOZA_USB_DUPLEX
void koza_duplex_fifo_init(void);
#endif
#ifdef KOZA_USB_HOST_TEST
static dwc2_regs_t fixture;
#define KOZA_DWC2_BASE ((uintptr_t)&fixture)
#else
#define KOZA_DWC2_BASE 0x40180000u
#endif
static const dwc2_controller_t _dwc2_controller[] = {{
    .reg_base = KOZA_DWC2_BASE,
    .irqnum = UINT32_MAX,
    .ep_count = DWC2_EP_MAX,
    .ep_in_count = 5,
    .otg_dfifo_depth = 968,
}};

// Intentionally unresolved until the hardware contracts have been measured.
void dwc2_clock_init(uint8_t rhport, tusb_role_t role);
void dwc2_phy_init(dwc2_regs_t *regs, uint8_t type);
void dwc2_phy_update(dwc2_regs_t *regs, uint8_t type);
void dwc2_phy_deinit(dwc2_regs_t *regs, uint8_t type);
void dwc2_dcd_int_enable(uint8_t rhport);
void dwc2_dcd_int_disable(uint8_t rhport);
void dwc2_remote_wakeup_delay(void);
#endif
