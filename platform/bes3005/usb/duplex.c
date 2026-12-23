// UAC2 digital loopback. All DCD and class callbacks run in the polling loop.
#include "tusb.h"
#include "device/dcd.h"
#include "dwc2_common.h"
#include "equalizer.h"
#include "headset.h"
#include "update.h"
#include "../irq.h"

#include "speaker.h"
enum { MIC_BYTES = TUD_AUDIO20_DESC_FEATURE_UNIT_LEN(1), MIC_SOURCE = MIC_UNIT };
enum {
    FEATURE_BYTES = TUD_AUDIO20_DESC_FEATURE_UNIT_LEN(2) + MIC_BYTES,
    SPEAKER_SOURCE = SPEAKER_UNIT
};
// One packet per millisecond, 48 frames. One per 125 us microframe was tried
// on T1: the polling loop then falls behind and EP0 answers come late
// (2026-12-23).
enum { IN_EP = 0x81, OUT_EP = 2, FRAMES = 6, MONO = 2 * FRAMES, STEREO = 4 * FRAMES, CLOCK_ID = 4 };
// High speed: bInterval counts 2^(n-1) microframes. Audio goes every
// microframe (6 frames at 48 kHz), as in the stock firmware: one packet per
// millisecond leaves the DWC2 core guessing the microframe parity the host
// uses. HID 7 is polled every 8 ms.
enum { ISO_INTERVAL = 1, HID_INTERVAL = 7 };
// HID on interface 3. EP2 IN uses the fixed TX2 FIFO. Report 1: consumer-
// control media keys, IN. Reports 2 and 3: the equalizer preset and the
// transparency level, one-byte vendor features the host reads and writes
// over EP0. Report 5: the hum filter on the recording, 0 or 1. Report 6: the
// noise reduction on the recording: 0 off, 1 gate, 2 spectral. Report 7:
// flash updates, 63 bytes each way (update.h).
enum { MEDIA_ID = 1, EQ_ID = 2, LEVEL_ID = 3, FILTER_ID = 5, NOISE_ID = 6 };
_Static_assert(UPDATE_REPORT_ID == 7, "report 7 is the update report");
static const uint8_t media_report[] = {TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(MEDIA_ID)),
                                       HID_USAGE_PAGE_N(HID_USAGE_PAGE_VENDOR, 2),
                                       HID_USAGE(1),
                                       HID_COLLECTION(HID_COLLECTION_APPLICATION),
                                       HID_REPORT_ID(EQ_ID) HID_USAGE(2),
                                       HID_LOGICAL_MIN(0),
                                       HID_LOGICAL_MAX(EQ_COUNT - 1),
                                       HID_REPORT_SIZE(8),
                                       HID_REPORT_COUNT(1),
                                       HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
                                       HID_REPORT_ID(LEVEL_ID) HID_USAGE(3),
                                       HID_LOGICAL_MIN(0),
                                       HID_LOGICAL_MAX_N(0xff, 2),
                                       HID_REPORT_SIZE(8),
                                       HID_REPORT_COUNT(1),
                                       HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
                                       HID_REPORT_ID(FILTER_ID) HID_USAGE(5),
                                       HID_LOGICAL_MAX(1),
                                       HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
                                       HID_REPORT_ID(NOISE_ID) HID_USAGE(6),
                                       HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
                                       HID_REPORT_ID(UPDATE_REPORT_ID) HID_USAGE(7),
                                       HID_LOGICAL_MAX_N(0xff, 2),
                                       HID_REPORT_COUNT(UPDATE_REPORT_BYTES),
                                       HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
                                       HID_COLLECTION_END};
static struct equalizer eq; // flat until the host selects a preset
enum { MEDIA_EP = 0x82, INTERFACES = 4, HID_BYTES = TUD_HID_DESC_LEN };
enum {
    TERMINALS = TUD_AUDIO20_DESC_INPUT_TERM_LEN + TUD_AUDIO20_DESC_OUTPUT_TERM_LEN,
    STREAM = 2 * TUD_AUDIO20_DESC_STD_AS_LEN + TUD_AUDIO20_DESC_CS_AS_INT_LEN +
        TUD_AUDIO20_DESC_TYPE_I_FORMAT_LEN + TUD_AUDIO20_DESC_STD_AS_ISO_EP_LEN +
        TUD_AUDIO20_DESC_CS_AS_ISO_EP_LEN,
    ENTITIES = TUD_AUDIO20_DESC_CLK_SRC_LEN + 2 * TERMINALS + FEATURE_BYTES,
    TOTAL = TUD_CONFIG_DESC_LEN + TUD_AUDIO20_DESC_IAD_LEN + TUD_AUDIO20_DESC_STD_AC_LEN +
        TUD_AUDIO20_DESC_CS_AC_LEN + ENTITIES + 2 * STREAM + HID_BYTES,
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
                                          // Live counters, read by the host at enumeration.
                                          .iSerialNumber = HEADSET_SERIAL,
                                          .bNumConfigurations = 1};
static const uint8_t config[] = {
    TUD_CONFIG_DESCRIPTOR(1, INTERFACES, 0, TOTAL, 0, 100),
    TUD_AUDIO20_DESC_IAD(0, 3, 0),
    TUD_AUDIO20_DESC_STD_AC(0, 0, 0),
    TUD_AUDIO20_DESC_CS_AC(0x0200, AUDIO20_FUNC_HEADSET, ENTITIES, 0),
    TUD_AUDIO20_DESC_CLK_SRC(CLOCK_ID, 5, 1, 0, 0),
    TUD_AUDIO20_DESC_INPUT_TERM(1, AUDIO_TERM_TYPE_IN_GENERIC_MIC, 0, CLOCK_ID, 1, 0, 0, 0, 0),
    TUD_AUDIO20_DESC_FEATURE_UNIT(MIC_UNIT, 1, 0, 15, 0),
    TUD_AUDIO20_DESC_OUTPUT_TERM(3, AUDIO_TERM_TYPE_USB_STREAMING, 0, MIC_SOURCE, CLOCK_ID, 0, 0),
    TUD_AUDIO20_DESC_INPUT_TERM(5, AUDIO_TERM_TYPE_USB_STREAMING, 0, CLOCK_ID, 2, 3, 0, 0, 0),
    TUD_AUDIO20_DESC_FEATURE_UNIT(SPEAKER_UNIT, 5, 0, 15, 0, 0),
    TUD_AUDIO20_DESC_OUTPUT_TERM(6, AUDIO_TERM_TYPE_OUT_GENERIC_SPEAKER, 0, SPEAKER_SOURCE,
                                 CLOCK_ID, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(1, 0, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(1, 1, 1, 0),
    TUD_AUDIO20_DESC_CS_AS_INT(3, 0, AUDIO20_FORMAT_TYPE_I, AUDIO20_DATA_FORMAT_TYPE_I_PCM, 1, 0,
                               0),
    TUD_AUDIO20_DESC_TYPE_I_FORMAT(2, 16),
    TUD_AUDIO20_DESC_STD_AS_ISO_EP(IN_EP, SYNC_DATA, MONO, ISO_INTERVAL),
    TUD_AUDIO20_DESC_CS_AS_ISO_EP(0, 0, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(2, 0, 0, 0),
    TUD_AUDIO20_DESC_STD_AS_INT(2, 1, 1, 0),
    TUD_AUDIO20_DESC_CS_AS_INT(5, 0, AUDIO20_FORMAT_TYPE_I, AUDIO20_DATA_FORMAT_TYPE_I_PCM, 2, 3,
                               0),
    TUD_AUDIO20_DESC_TYPE_I_FORMAT(2, 16),
    TUD_AUDIO20_DESC_STD_AS_ISO_EP(OUT_EP, SYNC_DATA, STEREO, ISO_INTERVAL),
    TUD_AUDIO20_DESC_CS_AS_ISO_EP(0, 0, 0, 0),
    TUD_HID_DESCRIPTOR(3, 0, HID_ITF_PROTOCOL_NONE, sizeof media_report, MEDIA_EP, 8, HID_INTERVAL),
};
_Static_assert(sizeof config == TOTAL, "Duplex descriptor length");
const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return media_report;
}
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t id, hid_report_type_t type, uint8_t *buf,
                               uint16_t length) {
    if (instance || type != HID_REPORT_TYPE_FEATURE || !length)
        return 0;
    if (id == UPDATE_REPORT_ID)
        return update_get(buf, length);
    if (id != EQ_ID && id != LEVEL_ID && id != FILTER_ID && id != NOISE_ID)
        return 0;
    buf[0] = (uint8_t)(id == EQ_ID       ? eq.preset
                       : id == LEVEL_ID  ? headset_transparency()
                       : id == FILTER_ID ? headset_filter()
                                         : headset_noise());
    return 1;
}
void tud_hid_set_report_cb(uint8_t instance, uint8_t id, hid_report_type_t type, const uint8_t *buf,
                           uint16_t length) {
    if (!instance && type == HID_REPORT_TYPE_FEATURE && id == UPDATE_REPORT_ID) {
        update_set(buf, length);
        return;
    }
    // The change slews over 20 ms in eq_render.
    if (instance || type != HID_REPORT_TYPE_FEATURE || length != 1)
        return;
    if (id == EQ_ID)
        headset_set_eq(buf[0]);
    if (id == LEVEL_ID)
        headset_set_transparency(buf[0]);
    if (id == FILTER_ID)
        headset_set_filter(buf[0]);
    if (id == NOISE_ID)
        headset_set_noise(buf[0]);
}
// From the main loop, while TinyUSB runs in the USB interrupt.
bool headset_media_send(uint16_t usage) {
    const uint32_t primask = irq_save();
    const bool sent = tud_hid_ready() && tud_hid_report(MEDIA_ID, &usage, sizeof usage);
    irq_restore(primask);
    return sent;
}
_Static_assert((unsigned)EQ_COUNT == (unsigned)HEADSET_PRESETS, "equalizer presets");
void headset_set_eq(uint32_t preset) {
    if (preset < EQ_COUNT)
        eq.preset = (enum preset)preset;
}
uint32_t headset_eq(void) {
    return eq.preset;
}

const uint8_t *tud_descriptor_device_cb(void) {
    return (const uint8_t *)&device;
}
// A high-speed device answers the qualifier: the same device at full speed.
const uint8_t *tud_descriptor_device_qualifier_cb(void) {
    static const tusb_desc_device_qualifier_t qualifier = {
        .bLength = sizeof(tusb_desc_device_qualifier_t),
        .bDescriptorType = TUSB_DESC_DEVICE_QUALIFIER,
        .bcdUSB = 0x0200,
        .bDeviceClass = 0xef,
        .bDeviceSubClass = 2,
        .bDeviceProtocol = 1,
        .bMaxPacketSize0 = 64,
        .bNumConfigurations = 1,
        .bReserved = 0};
    return (const uint8_t *)&qualifier;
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
    if (index == HEADSET_SERIAL && lang == language[1])
        return headset_serial();
    if (index == HEADSET_COUNTERS && lang == language[1])
        return headset_counters();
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

// Capture: blocks of 1 ms (48 samples) from capture_pcm, 6 per packet.
enum { BLOCK = 48 };
static int16_t queue[3][BLOCK];
static unsigned head, count, sent_in_block;
static bool sending;
#include "capture.h"
#include "../engine.h"
static uint32_t session_id;
uint32_t capture_session(void) {
    return sending ? session_id : 0;
}

bool capture_ready(void) {
    return sending && count < 3;
}

// From the main loop; the USB interrupt sends and resets the queue.
bool capture_submit(const int16_t samples[48]) {
    if (!samples)
        return false;
    const uint32_t primask = irq_save();
    const bool ready = capture_ready();
    if (ready) {
        memcpy(queue[(head + count) % 3], samples, sizeof queue[0]);
        ++count;
    }
    irq_restore(primask);
    return ready;
}

// Called after endpoint shutdown and FIFO flush on reset and configuration close.
void koza_duplex_fifo_init(void) {
    dwc2_regs_t *regs = DWC2_REG(0);
    regs->dieptxf[1] = TX2;
    regs->dieptxf[0] = TX1;
    regs->dieptxf0 = TX0;
    regs->grxfsiz = RX_WORDS;
    sending = false;
    head = count = sent_in_block = 0;
    engine_flush();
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
    if (r->wIndex == 2) {
        engine_flush();
        eq_start(&eq); // a new stream starts from clean filter history
    }
    if (r->wIndex != 1)
        return true;
    if (r->wValue == 1 && ++session_id == 0)
        ++session_id;
    if (r->wValue == 1)
        mic_apply();
    if (r->wIndex == 1)
        sending = r->wValue == 1;
    head = count = sent_in_block = 0;
    return true;
}

bool tud_audio_rx_done_isr(uint8_t port, uint16_t bytes, uint8_t function, uint8_t ep,
                           uint8_t alt) {
    int16_t stereo[FRAMES * 2];
    if (port || function || ep != OUT_EP || alt != 1)
        return false;
    if (tud_audio_read(stereo, STEREO) != STEREO || bytes != STEREO) {
        return true;
    }
    _Static_assert(sizeof(struct stereo) == 4, "PCM16 stereo frame");
    eq_render(&eq, (struct stereo *)(void *)stereo, FRAMES);
    engine_play((const struct stereo *)(const void *)stereo, FRAMES);
    return true;
}

bool tud_audio_tx_done_isr(uint8_t port, uint16_t sent, uint8_t function, uint8_t ep, uint8_t alt) {
    (void)sent;
    if (port || function || ep != IN_EP || alt != 1)
        return false;
    static const int16_t silence[FRAMES] = {0};
    if (tud_audio_write(count ? &queue[head][sent_in_block] : silence, MONO) != MONO)
        return false;
    if (count && (sent_in_block += FRAMES) == BLOCK) {
        sent_in_block = 0;
        head = (head + 1) % 3;
        --count;
    }
    return true;
}
