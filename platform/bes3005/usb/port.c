// TinyUSB glue shared by every T1 USB image: time, polled DCD and the
// warm handoff from the loader's connected controller.
#include "port.h"
#include "device/dcd.h"
#include "dwc2_common.h"
#include "tusb.h"

static uint32_t start_ticks;
static bool polling;

static uint32_t timer_ticks(void) {
    return *(volatile const uint32_t *)0x40004004u;
}

uint32_t tusb_time_millis_api(void) {
    return (start_ticks - timer_ticks()) / 16u;
}

void dwc2_dcd_int_enable(uint8_t rhport) {
    polling = rhport == 0;
}

void dwc2_dcd_int_disable(uint8_t rhport) {
    (void)rhport;
    polling = false;
}

bool dcd_init(uint8_t rhport, const tusb_rhport_init_t *init) {
    dwc2_regs_t *regs = DWC2_REG(0);
    if (rhport || init->speed != TUSB_SPEED_FULL || regs->gsnpsid != 0x5532400au ||
        regs->ghwcfg1 != 0 || regs->ghwcfg2 != 0x238ed950u || regs->ghwcfg3 != 0x03c8f4e8u ||
        regs->ghwcfg4 != 0xd7f08020u || regs->gahbcfg != 0x2fu || regs->gusbcfg != 0x40001440u ||
        regs->grxfsiz != 61 || regs->gnptxfsiz != 0x0021003du || regs->gdfifocfg != 0x03c80400u ||
        (regs->dcfg & 3u) != 3u || ((regs->dsts >> 1) & 3u) != 3u) {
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
    start_ticks = timer_ticks();
}

void port_poll(void) {
    if (polling)
        dcd_int_handler(0);
}

uint32_t port_ms(void) {
    return tusb_time_millis_api();
}

bool port_start(void) {
    const tusb_rhport_init_t init = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
    return tud_rhport_init(0, &init);
}

void port_task(void) {
    port_poll();
    tud_task_ext(0, false);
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
