// TinyUSB glue shared by every T1 USB image: time, polled DCD and the
// warm handoff from the loader's connected controller.
#include "port.h"
#include "../start.h"
#include "../timer0.h"
#include "../irq.h"
#include "../engine.h"
#include "../regs.h"
#include "../boot/cold.h"
#include "device/dcd.h"
#include "dwc2_common.h"
#include "tusb.h"

// TIMER0 counts down at 16 kHz and wraps after 74.6 h. The milliseconds are
// accumulated from the ticks between reads instead, so they wrap only after
// 49.7 days, and unsigned differences of them stay right across the wrap.
// The main loop reads the clock far more often than once per timer wrap.
static uint32_t last_ticks, rest_ticks, ms;

// Read from the main loop and from the USB interrupt.
uint32_t tusb_time_millis_api(void) {
    const uint32_t primask = irq_save();
    const uint32_t now = timer0_sample();
    rest_ticks += last_ticks - now;
    last_ticks = now;
    ms += rest_ticks / 16u;
    rest_ticks %= 16u;
    const uint32_t at = ms;
    irq_restore(primask);
    return at;
}

// USB runs from its interrupt, as the stock firmware does: at high speed an
// isochronous endpoint must be armed again within a 125 us microframe, which
// the polling loop cannot promise (T1, 2026-12-23). The handler serves the
// controller and then TinyUSB's events, so the class callbacks run here too.
static void usb_irq(void) {
    dcd_int_handler(0);
    tud_task_ext(0, false);
    engine_tx_service(); // about every microframe: SOF interrupts too
}

// Any other interrupt is not Koza's: switch it off.
static void stray_irq(void) {
    uint32_t ipsr;
    __asm volatile("mrs %0, ipsr" : "=r"(ipsr));
    const uint32_t n = (ipsr & 0x1ffu) - 16u;
    if (n < 256u)
        BES_REG(ARM_NVIC_ICER + 4u * (n / 32u)) = 1u << (n % 32u);
}

enum { VECTORS = 16 + 32 };
_Alignas(256) static uint32_t vectors[VECTORS];
static uint32_t caller_vtor;

static void vectors_install(void) {
    const uint32_t *old = (const uint32_t *)(uintptr_t)BES_REG(ARM_SCB_VTOR);
    caller_vtor = BES_REG(ARM_SCB_VTOR);
    for (unsigned i = 0; i < VECTORS; i++)
        vectors[i] = i < 16 ? old[i] : (uint32_t)(uintptr_t)stray_irq;
    vectors[16 + BES_USB_IRQ] = (uint32_t)(uintptr_t)usb_irq;
    BES_REG(ARM_NVIC_ICER) = 1u << BES_USB_IRQ;
    BES_REG(ARM_SCB_VTOR) = (uint32_t)(uintptr_t)vectors;
    __asm volatile("dsb\nisb" ::: "memory");
}

void dwc2_dcd_int_enable(uint8_t rhport) {
    if (rhport)
        return;
    BES_REG(ARM_NVIC_ICPR) = 1u << BES_USB_IRQ;
    BES_REG(ARM_NVIC_ISER) = 1u << BES_USB_IRQ;
}

void dwc2_dcd_int_disable(uint8_t rhport) {
    (void)rhport;
    BES_REG(ARM_NVIC_ICER) = 1u << BES_USB_IRQ;
    __asm volatile("dsb\nisb" ::: "memory");
}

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
    return true;
}

// High speed from any start, from the loader's or cold_start's full-speed
// state, in the stock firmware's order: leave the bus, PMU for USB, USB
// clocks and module reset, PHY open, release the PHY's suspend, then the core.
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

bool dcd_init(uint8_t rhport, const tusb_rhport_init_t *init) {
    dwc2_regs_t *regs = DWC2_REG(0);
    if (!core_hs(regs))
        return false;
    const tusb_speed_t speed = TUSB_SPEED_HIGH;
    // GUSBCFG: bits 4, 17 and 18 set by core_phy do not read back.
    const uint32_t gusbcfg_mask = 0x40003c68u, gusbcfg = 0x40001400u, dspd = 0;
    if (rhport || init->speed != speed || regs->gsnpsid != 0x5532400au || regs->ghwcfg1 != 0 ||
        regs->ghwcfg2 != 0x238ed950u || regs->ghwcfg3 != 0x03c8f4e8u ||
        regs->ghwcfg4 != 0xd7f08020u || regs->gahbcfg != 0x2fu ||
        (regs->gusbcfg & gusbcfg_mask) != gusbcfg || regs->grxfsiz != 61 ||
        regs->gnptxfsiz != 0x0021003du || regs->gdfifocfg != 0x03c80400u ||
        (regs->dcfg & 3u) != dspd) {
        return false;
    }

    regs->gahbcfg &= ~GAHBCFG_GINT;
    dcd_disconnect(0);
    uint32_t detached = timer0_sample();
    while (detached - timer0_sample() < 4000u) {
    }
    regs->daintmsk = 0;
    regs->gintmsk = GINTMSK_USBRST | GINTMSK_ENUMDNEM;
    regs->gintsts = UINT32_MAX;
    regs->gahbcfg |= GAHBCFG_GINT; // the core's interrupt line to the NVIC
    dcd_connect(0);
    return true;
}

void port_begin(void) {
    last_ticks = timer0_sample();
    rest_ticks = ms = 0;
}

uint32_t port_ms(void) {
    return tusb_time_millis_api();
}

KOZA_START bool port_start(void) {
    vectors_install();
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_HIGH};
    return tud_rhport_init(0, &init);
}

// Hand back the full-speed state the session found: a chip reset keeps it,
// and the stock firmware or the loader that starts next expects it.
void port_end(void) {
    dwc2_regs_t *regs = DWC2_REG(0);
    dwc2_dcd_int_disable(0);
    if (caller_vtor)
        BES_REG(ARM_SCB_VTOR) = caller_vtor;
    regs->gahbcfg &= ~GAHBCFG_GINT;
    dcd_disconnect(0);
    COLD_HS_DIAG[12] = 0x454e4400u | cold_hs_saved.valid; // "END"
    cold_hs_restore();
    // The core keeps its PHY selection across a chip reset: select the
    // full-speed transceiver again, as the loader leaves the core.
    COLD_HS_DIAG[14] = core_setup(regs, true);
    regs->gahbcfg &= ~GAHBCFG_GINT;
    COLD_HS_DIAG[13] = port_ms();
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
