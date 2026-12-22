// White-box checks of the pinned DCD. One simulated controller, no USB access.
// The firmware replaces the DCD FIFO allocator (koza_duplex_fifo_init in duplex.c).
#include <assert.h>
#include <stdio.h>
#include "dwc2_common.c"
#include "dcd_dwc2.c"

// The firmware's fixed FIFO layout (duplex.c) is not under test here.
void koza_duplex_fifo_init(void) {
}

static tusb_speed_t observed;
static unsigned resets;

void dcd_event_handler(const dcd_event_t *event, bool in_isr) {
    assert(in_isr && event->rhport == 0 && event->event_id == DCD_EVENT_BUS_RESET);
    observed = event->bus_reset.speed;
    ++resets;
}

static void check_profile(void) {
    fixture.gsnpsid = 0x5532400au;
    fixture.ghwcfg1 = 0;
    fixture.ghwcfg2 = 0x238ed950u;
    fixture.ghwcfg3 = 0x03c8f4e8u;
    fixture.ghwcfg4 = 0xd7f08020u;
    const dwc2_ghwcfg2_t cfg2 = {.value = fixture.ghwcfg2};
    const dwc2_ghwcfg3_t cfg3 = {.value = fixture.ghwcfg3};
    const dwc2_ghwcfg4_t cfg4 = {.value = fixture.ghwcfg4};
    assert(check_dwc2(&fixture));
    assert(cfg2.enable_dynamic_fifo && cfg4.dedicated_fifos);
    assert(cfg3.dfifo_depth == _dwc2_controller[0].otg_dfifo_depth);
    assert(cfg4.num_dev_in_eps == _dwc2_controller[0].ep_in_count);
    assert(dwc2_ep_count(&fixture) == DWC2_EP_MAX);
    assert(dma_device_enabled(&fixture));
    assert(dwc2_core_is_highspeed_phy(&fixture, true));
    assert(!dwc2_core_is_highspeed_phy(&fixture, false));
    fixture.dsts = 0x0041fe06u; // USB-03
    handle_enum_done(0);
    assert(resets == 1 && observed == TUSB_SPEED_FULL);
    fixture.dsts = 0; // Synthetic HS case
    handle_enum_done(0);
    assert(resets == 2 && observed == TUSB_SPEED_HIGH);
}

int main(void) {
    check_profile();
    puts("PASS DWC2 identity, FS/HS event decoding and DMA");
    return 0;
}
