// UAC2 synthetic mono source. No codec or analog path.
#include "tusb.h"
#include "device/dcd.h"
#include "dwc2_common.h"

enum { CLOCK_ID = 4, IN_EP = 0x81, PACKET = 96, RATE = 48000 };
static const tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0xef,
    .bDeviceSubClass = 2,
    .bDeviceProtocol = 1,
    .bMaxPacketSize0 = 64,
    .idVendor = 0xcafe,
    .idProduct = 0x4b5b,
    .bcdDevice = 0x0100,
    .iProduct = 1,
    .bNumConfigurations = 1,
};
enum {
    CONFIG_LEN = TUD_CONFIG_DESC_LEN + TUD_AUDIO20_MIC_ONE_CH_DESC_LEN -
    TUD_AUDIO20_DESC_FEATURE_UNIT_LEN(1)
};
static const uint8_t config[] = {
    TUD_CONFIG_DESCRIPTOR(1, 2, 0, CONFIG_LEN, 0, 100),
    TUD_AUDIO20_DESC_IAD(0, 2, 0),
    TUD_AUDIO20_DESC_STD_AC(0, 0, 0),
    TUD_AUDIO20_DESC_CS_AC(0x0200, AUDIO20_FUNC_MICROPHONE,
                           TUD_AUDIO20_DESC_CLK_SRC_LEN + TUD_AUDIO20_DESC_INPUT_TERM_LEN +
                               TUD_AUDIO20_DESC_OUTPUT_TERM_LEN,
                           0),
    // Fixed internal clock synchronized to USB SOF, read-only frequency.
    TUD_AUDIO20_DESC_CLK_SRC(CLOCK_ID, 5, 1, 0, 0),
    TUD_AUDIO20_DESC_INPUT_TERM(1, AUDIO_TERM_TYPE_IN_GENERIC_MIC, 0, CLOCK_ID, 1, 0, 0, 0, 0),
    TUD_AUDIO20_DESC_OUTPUT_TERM(3, AUDIO_TERM_TYPE_USB_STREAMING, 0, 1, CLOCK_ID, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(1, 0, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(1, 1, 1, 0),
    TUD_AUDIO20_DESC_CS_AS_INT(3, 0, AUDIO20_FORMAT_TYPE_I, AUDIO20_DATA_FORMAT_TYPE_I_PCM, 1, 0,
                               0),
    TUD_AUDIO20_DESC_TYPE_I_FORMAT(2, 16),
    TUD_AUDIO20_DESC_STD_AS_ISO_EP(
        IN_EP, (uint8_t)TUSB_XFER_ISOCHRONOUS | (uint8_t)TUSB_ISO_EP_ATT_SYNCHRONOUS, PACKET, 1),
    TUD_AUDIO20_DESC_CS_AS_ISO_EP(0, 0, 0, 0),
};
_Static_assert(sizeof config == CONFIG_LEN, "UAC2 length");
const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&device;
}
const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    return index ? NULL : config;
}
const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t lang) {
    static const uint16_t language[] = {0x0304, 0x0409};
    static const uint16_t product[] = {0x0314, 'K', 'o', 'z', 'a', ' ', 'T', 'o', 'n', 'e'};
    if (!index)
        return language;
    return index == 1 && lang == language[1] ? product : NULL;
}

bool dcd_edpt_iso_alloc(uint8_t port, uint8_t ep, uint16_t size) {
    // USB-03. Keep the inherited 32-word FIFO at word 94 intact.
    return !port && ep == IN_EP && size == PACKET && DWC2_REG(0)->dieptxf[0] == 0x0020005eu;
}

bool tud_audio_get_req_entity_cb(uint8_t port, const tusb_control_request_t *r) {
    static uint32_t rate = RATE;
    static uint8_t range[] = {1, 0, U32_TO_U8S_LE(RATE), U32_TO_U8S_LE(RATE), 0, 0, 0, 0};
    if (port || r->bmRequestType != 0xa1 || r->wIndex != (CLOCK_ID << 8) || r->wValue != 0x100 ||
        !r->wLength)
        return false;
    if (r->bRequest == 1)
        return tud_control_xfer(port, r, &rate, sizeof rate);
    if (r->bRequest == 2)
        return tud_control_xfer(port, r, range, sizeof range);
    return false;
}

// Exactly one period of a 1 kHz triangle per full-speed frame.
bool tud_audio_tx_done_isr(uint8_t port, uint16_t sent, uint8_t function, uint8_t ep, uint8_t alt) {
    (void)sent;
    if (port || function || ep != IN_EP || alt != 1)
        return false;
    int16_t samples[PACKET / 2];
    for (int i = 0; i < 48; ++i)
        samples[i] = (int16_t)(128 * ((i < 24 ? i : 48 - i) - 12));
    return tud_audio_write(samples, sizeof samples) == sizeof samples;
}
