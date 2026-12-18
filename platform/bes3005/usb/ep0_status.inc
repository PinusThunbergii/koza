// Include at the end of the pinned TinyUSB DWC2 driver, where
// dma_setup_prepare is visible. The controller can retire the OUT
// descriptor after the data callback. Leave an arriving SETUP alone.
#if defined(KOZA_USB_MIXER) || defined(KOZA_USB_SWITCH)
void dcd_edpt0_status_complete(uint8_t rhport, tusb_control_request_t const *request) {
    if (request->bmRequestType == 0x21 && request->wLength != 0) {
        dwc2_regs_t *regs = DWC2_REG(rhport);
        if (!(regs->epout[0].doepint & DOEPINT_STPKTRX)) {
            dma_setup_prepare(rhport);
        }
    }
}
#endif

#ifdef KOZA_USB_HEADSET
// tools/tinyusb.sh renames the driver's dcd_edpt_open, whose dynamic FIFO
// allocation does not know Koza's fixed layout. The only endpoint opened
// this way is the HID media-key IN endpoint 0x82, whose FIFO is TX2:
// 32 words at word 193 (duplex.c).
bool dcd_edpt_open(uint8_t rhport, tusb_desc_endpoint_t const *desc) {
    const dwc2_regs_t *regs = DWC2_REG(rhport);
    if (desc->bEndpointAddress != 0x82 || desc->bmAttributes.xfer != TUSB_XFER_INTERRUPT ||
        tu_edpt_packet_size(desc) > 4u * 32u || regs->dieptxf[1] != ((32u << 16) | 193u))
        return false;
    edpt_activate(rhport, desc);
    return true;
}
#endif
