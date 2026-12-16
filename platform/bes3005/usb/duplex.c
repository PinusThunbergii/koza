// UAC2 digital loopback. All DCD and class callbacks run in the polling loop.
#include "tusb.h"
#include "device/dcd.h"
#include "dwc2_common.h"

enum { IN_EP = 0x81, OUT_EP = 2, MONO = 96, STEREO = 192, FRAMES = 48, CLOCK_ID = 4 };
enum {
    TERMINALS = TUD_AUDIO20_DESC_INPUT_TERM_LEN + TUD_AUDIO20_DESC_OUTPUT_TERM_LEN,
    STREAM = 2 * TUD_AUDIO20_DESC_STD_AS_LEN + TUD_AUDIO20_DESC_CS_AS_INT_LEN +
        TUD_AUDIO20_DESC_TYPE_I_FORMAT_LEN + TUD_AUDIO20_DESC_STD_AS_ISO_EP_LEN +
        TUD_AUDIO20_DESC_CS_AS_ISO_EP_LEN,
    ENTITIES = TUD_AUDIO20_DESC_CLK_SRC_LEN + 2 * TERMINALS,
    TOTAL = TUD_CONFIG_DESC_LEN + TUD_AUDIO20_DESC_IAD_LEN + TUD_AUDIO20_DESC_STD_AC_LEN +
        TUD_AUDIO20_DESC_CS_AC_LEN + ENTITIES + 2 * STREAM,
    SYNC_DATA = (unsigned)TUSB_XFER_ISOCHRONOUS | (unsigned)TUSB_ISO_EP_ATT_SYNCHRONOUS
};
static const tusb_desc_device_t device = {.bLength = sizeof(tusb_desc_device_t),
                                          .bDescriptorType = TUSB_DESC_DEVICE,
                                          .bcdUSB = 0x0200,
                                          .bDeviceClass = 0xef,
                                          .bDeviceSubClass = 2,
                                          .bDeviceProtocol = 1,
                                          .bMaxPacketSize0 = 64,
                                          .idVendor = 0xcafe,
                                          .idProduct = 0x4b5c,
                                          .bcdDevice = 0x0100,
                                          .iProduct = 1,
                                          .bNumConfigurations = 1};
static const uint8_t config[] = {
    TUD_CONFIG_DESCRIPTOR(1, 3, 0, TOTAL, 0, 100),
    TUD_AUDIO20_DESC_IAD(0, 3, 0),
    TUD_AUDIO20_DESC_STD_AC(0, 0, 0),
    TUD_AUDIO20_DESC_CS_AC(0x0200, AUDIO20_FUNC_HEADSET, ENTITIES, 0),
    TUD_AUDIO20_DESC_CLK_SRC(CLOCK_ID, 5, 1, 0, 0),
    TUD_AUDIO20_DESC_INPUT_TERM(1, AUDIO_TERM_TYPE_IN_GENERIC_MIC, 0, CLOCK_ID, 1, 0, 0, 0, 0),
    TUD_AUDIO20_DESC_OUTPUT_TERM(3, AUDIO_TERM_TYPE_USB_STREAMING, 0, 1, CLOCK_ID, 0, 0),
    TUD_AUDIO20_DESC_INPUT_TERM(5, AUDIO_TERM_TYPE_USB_STREAMING, 0, CLOCK_ID, 2, 3, 0, 0, 0),
    TUD_AUDIO20_DESC_OUTPUT_TERM(6, AUDIO_TERM_TYPE_OUT_GENERIC_SPEAKER, 0, 5, CLOCK_ID, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(1, 0, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(1, 1, 1, 0),
    TUD_AUDIO20_DESC_CS_AS_INT(3, 0, AUDIO20_FORMAT_TYPE_I, AUDIO20_DATA_FORMAT_TYPE_I_PCM, 1, 0,
                               0),
    TUD_AUDIO20_DESC_TYPE_I_FORMAT(2, 16),
    TUD_AUDIO20_DESC_STD_AS_ISO_EP(IN_EP, SYNC_DATA, MONO, 1),
    TUD_AUDIO20_DESC_CS_AS_ISO_EP(0, 0, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(2, 0, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(2, 1, 1, 0),
    TUD_AUDIO20_DESC_CS_AS_INT(5, 0, AUDIO20_FORMAT_TYPE_I, AUDIO20_DATA_FORMAT_TYPE_I_PCM, 2, 3,
                               0),
    TUD_AUDIO20_DESC_TYPE_I_FORMAT(2, 16),
    TUD_AUDIO20_DESC_STD_AS_ISO_EP(OUT_EP, SYNC_DATA, STEREO, 1),
    TUD_AUDIO20_DESC_CS_AS_ISO_EP(0, 0, 0, 0),
};
_Static_assert(sizeof config == TOTAL, "Duplex descriptor length");
const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&device;
}
const uint8_t *tud_descriptor_configuration_cb(uint8_t index) {
    return index ? NULL : config;
}
const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t lang) {
    static const uint16_t language[] = {0x0304, 0x0409};
    static const uint16_t product[] = {0x0318, 'K', 'o', 'z', 'a', ' ',
                                       'D',    'u', 'p', 'l', 'e', 'x'};
    if (!index)
        return language;
    return index == 1 && lang == language[1] ? product : NULL;
}

enum {
    RX_WORDS = 128,
    TX0 = (33u << 16) | 128u,
    TX1 = (32u << 16) | 161u,
    TX2 = (32u << 16) | 193u
};
_Static_assert(RX_WORDS >= 14 + 2 * (STEREO / 4 + 1) + 2 * 7 && 193 + 32 <= 968,
               "DWC2 FIFO layout");

#ifdef KOZA_USB_BRIDGE
#include "bridge.h"
#else
static int16_t queue[3][FRAMES];
static unsigned head, count;
static bool sending;
#endif

// Called after endpoint shutdown and FIFO flush on reset and configuration close.
void koza_duplex_fifo_init(void) {
    dwc2_regs_t *regs = DWC2_REG(0);
    regs->dieptxf[1] = TX2;
    regs->dieptxf[0] = TX1;
    regs->dieptxf0 = TX0;
    regs->grxfsiz = RX_WORDS;
#ifdef KOZA_USB_BRIDGE
    bridge_cancel();
#else
    sending = false;
    head = count = 0;
#endif
}

bool dcd_edpt_iso_alloc(uint8_t port, uint8_t ep, uint16_t size) {
    const dwc2_regs_t *regs = DWC2_REG(0);
    return !port && regs->gdfifocfg == 0x03c80400u && regs->grxfsiz == RX_WORDS &&
           regs->dieptxf0 == TX0 && regs->dieptxf[0] == TX1 && regs->dieptxf[1] == TX2 &&
           ((ep == IN_EP && size == MONO) || (ep == OUT_EP && size == STEREO));
}

bool tud_audio_set_itf_cb(uint8_t port, const tusb_control_request_t *r) {
    if (port)
        return false;
#ifdef KOZA_USB_BRIDGE
    if (r->wIndex == 2 && !r->wValue)
        bridge_cancel();
#else
    if (r->wIndex == 1)
        sending = r->wValue == 1;
    head = count = 0;
#endif
    return true;
}

bool tud_audio_rx_done_isr(uint8_t port, uint16_t bytes, uint8_t function, uint8_t ep,
                           uint8_t alt) {
    int16_t stereo[FRAMES * 2];
    if (port || function || ep != OUT_EP || alt != 1)
        return false;
    if (tud_audio_read(stereo, STEREO) != STEREO || bytes != STEREO) {
#ifdef KOZA_USB_BRIDGE
        bridge_packet(NULL);
#endif
        return true;
    }
#ifdef KOZA_USB_BRIDGE
    bridge_packet(stereo);
#else
    if (!sending || count == 3)
        return true;
    int16_t *mono = queue[(head + count) % 3];
    for (unsigned i = 0; i < FRAMES; ++i)
        mono[i] = (int16_t)(((int32_t)stereo[2 * i] - stereo[2 * i + 1]) / 2);
    ++count;
#endif
    return true;
}

bool tud_audio_tx_done_isr(uint8_t port, uint16_t sent, uint8_t function, uint8_t ep, uint8_t alt) {
    (void)sent;
    if (port || function || ep != IN_EP || alt != 1)
        return false;
#ifdef KOZA_USB_BRIDGE
    uint16_t status[FRAMES] = {0};
    bridge_report(status);
    return tud_audio_write(status, MONO) == MONO;
#else
    static const int16_t silence[FRAMES] = {0};
    if (tud_audio_write(count ? queue[head] : silence, MONO) != MONO)
        return false;
    if (count) {
        head = (head + 1) % 3;
        --count;
    }
    return true;
#endif
}
