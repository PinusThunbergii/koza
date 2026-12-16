// White-box checks of the pinned DCD. One simulated controller, no USB access.
#include <assert.h>
#include <stdio.h>
#include "dwc2_common.c"
#include "dcd_dwc2.c"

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

static void check_fifo(void) {
    dfifo_device_init(0);
    assert(fixture.grxfsiz == 62);
    assert(fixture.gdfifocfg == ((954u << 16) | 954u));
    assert(fixture.dieptxf0 == ((16u << 16) | 938u));
    assert(dcd_edpt_iso_alloc(0, 0x01, CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX));
    assert(dcd_edpt_iso_alloc(0, 0x81, CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX));
    assert(dcd_edpt_iso_alloc(0, 0x82, 4));
    const tusb_desc_endpoint_t hid = {.bEndpointAddress = 0x83,
                                      .bmAttributes.xfer = TUSB_XFER_INTERRUPT,
                                      .wMaxPacketSize = 8,
                                      .bInterval = 4};
    assert(dcd_edpt_open(0, &hid));
    assert(fixture.dieptxf[0] == ((4u << 16) | 934u));
    assert(fixture.dieptxf[1] == ((1u << 16) | 933u));
    assert(fixture.dieptxf[2] == ((2u << 16) | 931u));
    assert(_dcd_data.dfifo_top == 931 && _dcd_data.allocated_epin_count == 4);
    assert(fixture.grxfsiz == 62);
    // Consume the last IN slot, then reject EP5 IN and out-of-range EP7 OUT.
    assert(dcd_edpt_iso_alloc(0, 0x84, 8));
    assert(!dcd_edpt_iso_alloc(0, 0x85, 8));
    assert(!dcd_edpt_iso_alloc(0, 0x07, 8));
    assert(_dcd_data.dfifo_top == 929 && _dcd_data.allocated_epin_count == 5);
    // Force a collision with the shared RX allocation.
    _dcd_data.dfifo_top = fixture.grxfsiz;
    assert(!dcd_edpt_iso_alloc(0, 0x02, 128));
    assert(fixture.grxfsiz == 62);
}

int main(void) {
    check_profile();
    check_fifo();
    puts("PASS DWC2 identity, FS/HS event decoding, DMA, FIFO layout and limits");
    return 0;
}
