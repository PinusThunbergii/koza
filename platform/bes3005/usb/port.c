// TinyUSB glue shared by every T1 USB image: time, polled DCD and the
// warm handoff from the loader's connected controller.
#include "port.h"
#include "device/dcd.h"
#include "dwc2_common.h"
#include "tusb.h"
#ifdef KOZA_USB_HS
#include "../boot/cold.h"
#endif

static bool polling;

// TIMER0 counts down at 16 kHz and wraps after 74.6 h. The milliseconds are
// accumulated from the ticks between reads instead, so they wrap only after
// 49.7 days, and unsigned differences of them stay right across the wrap.
// The main loop reads the clock far more often than once per timer wrap.
static uint32_t last_ticks, rest_ticks, ms;

static uint32_t timer_ticks(void) {
    return *(volatile const uint32_t *)0x40004004u;
}

uint32_t tusb_time_millis_api(void) {
    const uint32_t now = timer_ticks();
    rest_ticks += last_ticks - now;
    last_ticks = now;
    ms += rest_ticks / 16u;
    rest_ticks %= 16u;
    return ms;
}

void dwc2_dcd_int_enable(uint8_t rhport) {
    polling = rhport == 0;
}

void dwc2_dcd_int_disable(uint8_t rhport) {
    (void)rhport;
    polling = false;
}

#if defined(KOZA_STANDALONE) || defined(KOZA_USB_HS)
static bool cold_start;
// Soft reset of the core, bounded: CSRST clears itself on this core revision.
static uint32_t reset_step; // the step a failed reset stopped at, for diagnostics
static bool core_reset(dwc2_regs_t *regs) {
    unsigned i = 0;
    reset_step = 1;
    while (!(regs->grstctl & GRSTCTL_AHBIDL))
        if (++i == 100000u)
            return false;
    reset_step = 2;
    regs->grstctl |= GRSTCTL_CSRST;
    while (regs->grstctl & GRSTCTL_CSRST)
        if (++i == 200000u)
            return false;
    reset_step = 3;
    while (!(regs->grstctl & GRSTCTL_AHBIDL))
        if (++i == 300000u)
            return false;
    reset_step = 0;
    return true;
}

// Device mode, a turnaround of 5 and the PHY: the full-speed transceiver
// as the loader leaves GUSBCFG (0x40001440), or the 8-bit UTMI+ high-speed
// PHY (PHYSEL clear), as the SDK's device init selects them.
static void core_phy(dwc2_regs_t *regs, bool full_speed) {
    // High speed also sets bits 4, 17 and 18 (UTMI select, ULPI FS/LS and
    // auto-resume) as the stock firmware does; they need not read back.
    const uint32_t hs = full_speed ? 0 : 1u << 4 | 1u << 17 | 1u << 18;
    regs->gusbcfg =
        (regs->gusbcfg & ~(GUSBCFG_TRDT_Msk | GUSBCFG_PHYIF16 | (1u << 5) | GUSBCFG_PHYSEL)) |
        GUSBCFG_FDMOD | hs | (full_speed ? GUSBCFG_PHYSEL : 0) | 5u << GUSBCFG_TRDT_Pos;
}

// PHY selection between two soft resets, the speed (DCFG 3 full, 0 high)
// with a STALL on a non-zero status OUT, the loader's FIFO sizes, DMA with
// 16-word bursts. B-session valid is forced if VBUS is not sensed.
static bool core_setup(dwc2_regs_t *regs, bool full_speed) {
    if (!core_reset(regs))
        return false;
    core_phy(regs, full_speed);
    if (!core_reset(regs))
        return false;
    core_phy(regs, full_speed);
    regs->dcfg = (regs->dcfg & ~(DCFG_DSPD_Msk | DCFG_PFIVL_Msk)) |
                 (full_speed ? 3u : 0u) << DCFG_DSPD_Pos | DCFG_NZLSOHSK;
    regs->grxfsiz = 61;
    regs->gnptxfsiz = 0x0021003du;
    regs->gdfifocfg = 0x03c80400u;
    regs->gahbcfg = GAHBCFG_DMAEN | 7u << GAHBCFG_HBSTLEN_Pos;
    regs->gahbcfg |= GAHBCFG_GINT;
    if (!(regs->gotgctl & GOTGCTL_BSESVLD))
        regs->gotgctl |= GOTGCTL_BVALOEN | GOTGCTL_BVALOVAL;
    cold_start = true;
    return true;
}
#endif

#ifdef KOZA_USB_HS
// High speed from any start, in the stock firmware's order: leave the bus,
// PMU for USB, USB clocks and module reset, PHY open, release the PHY's
// suspend, then the core.
static bool core_hs(dwc2_regs_t *regs) {
    regs->gahbcfg &= ~GAHBCFG_GINT;
    dcd_disconnect(0);
    if (!ispi_setup() || !cold_hs_save() || !cold_pmu_usb_hs() || !cold_usb_hs_clocks() ||
        !cold_phy_hs())
        return false;
    cold_usbif_hs();
    const bool ok = core_setup(regs, false);
    COLD_HS_DIAG[0] = 0x4b5a4853u; // "SHZK"
    COLD_HS_DIAG[1] = (uint32_t)ok | reset_step << 4 | (regs->grstctl & 0xfff00000u);
    COLD_HS_DIAG[3] = regs->gusbcfg;
    COLD_HS_DIAG[4] = regs->dcfg;
    COLD_HS_DIAG[5] = regs->gotgctl;
    return ok;
}
#endif

#ifdef KOZA_STANDALONE

// A start without the loader leaves the core unconfigured (GAHBCFG 0,
// GUSBCFG 0x1400 on T1): configure it as the SDK's full-speed device init
// does and as the loader leaves it.
static bool core_cold(dwc2_regs_t *regs) {
    if (regs->gahbcfg || (regs->gusbcfg & GUSBCFG_PHYSEL))
        return true;
    return core_setup(regs, true);
}
#endif

bool dcd_init(uint8_t rhport, const tusb_rhport_init_t *init) {
    dwc2_regs_t *regs = DWC2_REG(0);
#ifdef KOZA_USB_HS
    if (!core_hs(regs))
        return false;
    const tusb_speed_t speed = TUSB_SPEED_HIGH;
    const uint32_t gusbcfg_mask = 0x40003c68u, gusbcfg = 0x40001400u, dspd = 0;
    const bool speed_ok = true; // not enumerated yet
#else
#ifdef KOZA_STANDALONE
    if (!core_cold(regs))
        return false;
    // Before the first enumeration the speed status is not yet full speed.
    const bool speed_ok = cold_start || ((regs->dsts >> 1) & 3u) == 3u;
#else
    const bool speed_ok = ((regs->dsts >> 1) & 3u) == 3u;
#endif
    const tusb_speed_t speed = TUSB_SPEED_FULL;
    const uint32_t gusbcfg_mask = UINT32_MAX, gusbcfg = 0x40001440u, dspd = 3;
#endif
    if (rhport || init->speed != speed || regs->gsnpsid != 0x5532400au || regs->ghwcfg1 != 0 ||
        regs->ghwcfg2 != 0x238ed950u || regs->ghwcfg3 != 0x03c8f4e8u ||
        regs->ghwcfg4 != 0xd7f08020u || regs->gahbcfg != 0x2fu ||
        (regs->gusbcfg & gusbcfg_mask) != gusbcfg || regs->grxfsiz != 61 ||
        regs->gnptxfsiz != 0x0021003du || regs->gdfifocfg != 0x03c80400u ||
        (regs->dcfg & 3u) != dspd || !speed_ok) {
        return false;
    }

    regs->gahbcfg &= ~GAHBCFG_GINT;
    dcd_disconnect(0);
    uint32_t detached = timer_ticks();
    while (detached - timer_ticks() < 4000u) {
    }
    regs->daintmsk = 0;
    regs->gintmsk = GINTMSK_USBRST | GINTMSK_ENUMDNEM;
    regs->gintsts = UINT32_MAX;
    dcd_connect(0);
    return true;
}

void port_begin(void) {
    last_ticks = timer_ticks();
    rest_ticks = ms = 0;
}

void port_poll(void) {
#ifdef KOZA_USB_HS
    COLD_HS_DIAG[6] = DWC2_REG(0)->dsts;
#endif
    if (polling)
        dcd_int_handler(0);
}

uint32_t port_ms(void) {
    return tusb_time_millis_api();
}

bool port_start(void) {
#ifdef KOZA_USB_HS
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_HIGH};
#else
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
#endif
    return tud_rhport_init(0, &init);
}

void port_task(void) {
    port_poll();
    tud_task_ext(0, false);
}

void port_end(void) {
#ifdef KOZA_USB_HS
    dwc2_regs_t *regs = DWC2_REG(0);
    regs->gahbcfg &= ~GAHBCFG_GINT;
    dcd_disconnect(0);
    COLD_HS_DIAG[12] = 0x454e4400u | cold_hs_saved.valid; // "END"
    cold_hs_restore();
    COLD_HS_DIAG[13] = port_ms();
#endif
}

void port_connect(bool on) {
    if (on)
        dcd_connect(0);
    else
        dcd_disconnect(0);
}

bool port_mounted(void) {
    return tud_mounted();
}
