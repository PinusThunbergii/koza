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
