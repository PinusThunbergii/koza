// UAC2 digital loopback. All DCD and class callbacks run in the polling loop.
#include "tusb.h"
#include "device/dcd.h"
#include "dwc2_common.h"
#ifdef KOZA_USB_HEADSET
#include "equalizer.h"
#include "headset.h"
#endif

#ifdef KOZA_USB_MIXER
#include "speaker.h"
#ifdef KOZA_USB_HEADSET
enum { MIC_BYTES = TUD_AUDIO20_DESC_FEATURE_UNIT_LEN(1), MIC_SOURCE = MIC_UNIT };
#else
enum { MIC_BYTES = 0, MIC_SOURCE = 1 };
#endif
enum {
    FEATURE_BYTES = TUD_AUDIO20_DESC_FEATURE_UNIT_LEN(2) + MIC_BYTES,
    SPEAKER_SOURCE = SPEAKER_UNIT
};
#else
enum { FEATURE_BYTES = 0, SPEAKER_SOURCE = 5, MIC_SOURCE = 1 };
#endif
enum { IN_EP = 0x81, OUT_EP = 2, MONO = 96, STEREO = 192, FRAMES = 48, CLOCK_ID = 4 };
// One packet per millisecond at either speed: bInterval counts frames at full
// speed and 2^(n-1) microframes at high speed. HID polls about every 8-10 ms.
#ifdef KOZA_USB_HS
enum { ISO_INTERVAL = 4, HID_INTERVAL = 7 };
#else
enum { ISO_INTERVAL = 1, HID_INTERVAL = 10 };
#endif
#ifdef KOZA_USB_HEADSET
// HID on interface 3. EP2 IN uses the fixed TX2 FIFO. Report 1: consumer-
// control media keys, IN. Reports 2 and 3: the equalizer preset and the
// transparency level, one-byte vendor features the host reads and writes
// over EP0. Report 5: the hum filter on the recording, 0 or 1. Report 6: the
// noise reduction on the recording: 0 off, 1 gate, 2 spectral.
enum { MEDIA_ID = 1, EQ_ID = 2, LEVEL_ID = 3, PEEK_ID = 4, FILTER_ID = 5, NOISE_ID = 6 };
static const uint8_t media_report[] = {
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(MEDIA_ID)),
    HID_USAGE_PAGE_N(HID_USAGE_PAGE_VENDOR, 2), HID_USAGE(1),
    HID_COLLECTION(HID_COLLECTION_APPLICATION), HID_REPORT_ID(EQ_ID) HID_USAGE(2),
    HID_LOGICAL_MIN(0), HID_LOGICAL_MAX(EQ_COUNT - 1), HID_REPORT_SIZE(8), HID_REPORT_COUNT(1),
    HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE), HID_REPORT_ID(LEVEL_ID) HID_USAGE(3),
    HID_LOGICAL_MIN(0), HID_LOGICAL_MAX_N(0xff, 2), HID_REPORT_SIZE(8), HID_REPORT_COUNT(1),
    HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE), HID_REPORT_ID(FILTER_ID) HID_USAGE(5),
    HID_LOGICAL_MAX(1), HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
    HID_REPORT_ID(NOISE_ID) HID_USAGE(6), HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
#ifdef KOZA_HEADSET_PEEK
    // Diagnostic: report 4, eight bytes,
    // address then value, see peek().
    HID_REPORT_ID(PEEK_ID) HID_USAGE(4), HID_REPORT_COUNT(8),
    HID_FEATURE(HID_DATA | HID_VARIABLE | HID_ABSOLUTE),
#endif
    HID_COLLECTION_END};
#ifdef KOZA_HEADSET_PEEK
#include "analog.h"
// Diagnostic register access for finding the codec's IIR coefficient memory.
// Setting report 4 to {address, value} (little endian) reads the word, or
// writes the value first when address bit 0 is set; getting report 4 returns
// {address, word}. Only the codec block, the first CMU words and the GPIO
// output word (the LEDs, to mark test phases for a listener) are reachable,
// and for reading also the flash controller's first words, the flash, the
// GPIO input word (0x40001050) and the PMU (0x50010000 | reg << 2).
// 0x50000000 | page << 10 | reg << 2 is an analog register (16 bits); a
// failed analog access reads 0xffffffff.
static uint32_t peek_at, peek_word;
static void peek(const uint8_t *buf) {
    uint32_t at = 0, value = 0;
    for (unsigned i = 0; i < 4; i++) {
        at |= (uint32_t)buf[i] << (8 * i);
        value |= (uint32_t)buf[4 + i] << (8 * i);
    }
    const bool write = at & 1u;
    at &= ~3u;
    if (!write && at >= 0x50010000u && at < 0x50010400u) { // PMU, read only
        uint16_t v = 0;
        const bool ok = t1_peek_pmu((uint8_t)((at >> 2) & 0xffu), &v);
        peek_at = at;
        peek_word = ok ? v : 0xffffffffu;
        return;
    }
    if (at >= 0x50000000u && at < 0x50000800u) {
        uint16_t v = 0;
        const bool ok = t1_peek_analog((at >> 10) & 1u, (uint8_t)((at >> 2) & 0xffu), write,
                                       (uint16_t)value, &v);
        peek_at = at;
        peek_word = ok ? v : 0xffffffffu;
        return;
    }
    // Read only: the flash controller's mode and status words (not 0x10, the
    // RX FIFO, which a read pops) and the flash through its uncached alias.
    const bool look = !write && ((at >= 0x40140000u && at < 0x40140020u && at != 0x40140010u) ||
                                 (at >= 0x38000000u && at < 0x38080000u) || at == 0x40001050u);
    if (!look && !((at >= 0x40300000u && at < 0x40310000u) ||
                   (at >= 0x40000000u && at < 0x40000100u) || at == 0x40001000u))
        return;
    volatile uint32_t *const word = (volatile uint32_t *)at;
    if (write)
        *word = value;
    peek_at = at;
    peek_word = *word;
}
#endif
static struct equalizer eq; // flat until the host selects a preset
enum { MEDIA_EP = 0x82, INTERFACES = 4, HID_BYTES = TUD_HID_DESC_LEN };
#else
enum { INTERFACES = 3, HID_BYTES = 0 };
#endif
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
#ifdef KOZA_USB_HEADSET
                                          // Live counters, read by the host at enumeration.
                                          .iSerialNumber = HEADSET_SERIAL,
#endif
                                          .bNumConfigurations = 1};
static const uint8_t config[] = {
    TUD_CONFIG_DESCRIPTOR(1, INTERFACES, 0, TOTAL, 0, 100),
    TUD_AUDIO20_DESC_IAD(0, 3, 0),
    TUD_AUDIO20_DESC_STD_AC(0, 0, 0),
    TUD_AUDIO20_DESC_CS_AC(0x0200, AUDIO20_FUNC_HEADSET, ENTITIES, 0),
#ifdef KOZA_USB_SWITCH
    TUD_AUDIO20_DESC_CLK_SRC(CLOCK_ID, 7, 3, 0, 0),
#else
    TUD_AUDIO20_DESC_CLK_SRC(CLOCK_ID, 5, 1, 0, 0),
#endif
    TUD_AUDIO20_DESC_INPUT_TERM(1, AUDIO_TERM_TYPE_IN_GENERIC_MIC, 0, CLOCK_ID, 1, 0, 0, 0, 0),
#if defined(KOZA_USB_MIXER) && defined(KOZA_USB_HEADSET)
    TUD_AUDIO20_DESC_FEATURE_UNIT(MIC_UNIT, 1, 0, 15, 0),
#endif
    TUD_AUDIO20_DESC_OUTPUT_TERM(3, AUDIO_TERM_TYPE_USB_STREAMING, 0, MIC_SOURCE, CLOCK_ID, 0, 0),
    TUD_AUDIO20_DESC_INPUT_TERM(5, AUDIO_TERM_TYPE_USB_STREAMING, 0, CLOCK_ID, 2, 3, 0, 0, 0),
#ifdef KOZA_USB_MIXER
    TUD_AUDIO20_DESC_FEATURE_UNIT(SPEAKER_UNIT, 5, 0, 15, 0, 0),
#endif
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
#ifdef KOZA_USB_HEADSET
    TUD_HID_DESCRIPTOR(3, 0, HID_ITF_PROTOCOL_NONE, sizeof media_report, MEDIA_EP, 8, HID_INTERVAL),
#endif
};
_Static_assert(sizeof config == TOTAL, "Duplex descriptor length");
#ifdef KOZA_USB_HEADSET
const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance) {
    (void)instance;
    return media_report;
}
uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t id, hid_report_type_t type, uint8_t *buf,
                               uint16_t length) {
#ifdef KOZA_HEADSET_PEEK
    if (!instance && id == PEEK_ID && type == HID_REPORT_TYPE_FEATURE && length >= 8) {
        for (unsigned i = 0; i < 4; i++) {
            buf[i] = (uint8_t)(peek_at >> (8 * i));
            buf[4 + i] = (uint8_t)(peek_word >> (8 * i));
        }
        return 8;
    }
#endif
    if (instance || (id != EQ_ID && id != LEVEL_ID && id != FILTER_ID && id != NOISE_ID) ||
        type != HID_REPORT_TYPE_FEATURE || !length)
        return 0;
    buf[0] = (uint8_t)(id == EQ_ID       ? eq.preset
                       : id == LEVEL_ID  ? headset_transparency()
                       : id == FILTER_ID ? headset_filter()
                                         : headset_noise());
    return 1;
}
void tud_hid_set_report_cb(uint8_t instance, uint8_t id, hid_report_type_t type, const uint8_t *buf,
                           uint16_t length) {
    // The change slews over 20 ms in eq_render.
#ifdef KOZA_HEADSET_PEEK
    if (!instance && id == PEEK_ID && type == HID_REPORT_TYPE_FEATURE && length == 8) {
        peek(buf);
        return;
    }
#endif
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
bool headset_media_send(uint16_t usage) {
    return tud_hid_ready() && tud_hid_report(MEDIA_ID, &usage, sizeof usage);
}
_Static_assert((unsigned)EQ_COUNT == (unsigned)HEADSET_PRESETS, "equalizer presets");
void headset_set_eq(uint32_t preset) {
    if (preset < EQ_COUNT)
        eq.preset = (enum preset)preset;
}
uint32_t headset_eq(void) {
    return eq.preset;
}
#endif

#ifdef KOZA_USB_HS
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
#endif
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
#ifdef KOZA_USB_HEADSET
    if (index == HEADSET_SERIAL && lang == language[1])
        return headset_serial();
    if (index == HEADSET_COUNTERS && lang == language[1])
        return headset_counters();
#endif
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

#if defined(KOZA_USB_CAPTURE) && defined(KOZA_USB_BRIDGE)
#error USB IN cannot carry capture and bridge diagnostics simultaneously
#endif
#ifdef KOZA_USB_BRIDGE
#include "bridge.h"
#else
#ifdef KOZA_USB_44100
#ifdef KOZA_USB_SWITCH
void clock_stream(unsigned interface, bool active);
bool clock_48k(void);
#endif
// IN and OUT can put their extra frame in different milliseconds.
enum { CAPACITY = 3 * FRAMES };
static int16_t queue[CAPACITY];
static unsigned phase;
static bool primed;
#else
static int16_t queue[3][FRAMES];
#endif
static unsigned head, count;
static bool sending;
#ifdef KOZA_USB_CAPTURE
#include "capture.h"
#ifdef KOZA_USB_HEADSET
#include "../engine.h"
#endif
#ifdef KOZA_USB_CAPTURE_STATS
#include "capture_stats.h"
void capture_report(uint32_t report[24]);
#endif
static uint32_t session_id;
uint32_t capture_session(void) {
    return sending ? session_id : 0;
}

bool capture_ready(void) {
#ifdef KOZA_USB_44100
    return sending && count <= CAPACITY - FRAMES;
#else
    return sending && count < 3;
#endif
}

bool capture_submit(const int16_t samples[48]) {
    if (!capture_ready() || !samples)
        return false;
#ifdef KOZA_USB_44100
    for (unsigned i = 0; i < FRAMES; ++i)
        queue[(head + count++) % CAPACITY] = samples[i];
#else
    memcpy(queue[(head + count) % 3], samples, MONO);
    ++count;
#endif
    return true;
}
#endif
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
#ifdef KOZA_USB_44100
#ifdef KOZA_USB_SWITCH
    clock_stream(1, false);
    clock_stream(2, false);
#endif
    phase = 0;
    primed = false;
#endif
    sending = false;
    head = count = 0;
#ifdef KOZA_USB_HEADSET
    engine_flush();
#endif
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
#ifdef KOZA_STREAM
    if (r->wIndex == 2 && !r->wValue)
        bridge_interface_close();
    if (r->wIndex == 2 && r->wValue == 1) {
        bridge_open();
#ifdef KOZA_USB_MIXER
        speaker_apply();
#elif defined(KOZA_USB_PLAYER)
        bridge_gain(8192);
#endif
    }
#else
    if (r->wIndex == 2 && !r->wValue)
        bridge_cancel();
#endif
#else
#ifdef KOZA_USB_CAPTURE
#ifdef KOZA_USB_HEADSET
    if (r->wIndex == 2) {
        engine_flush();
        eq_start(&eq); // a new stream starts from clean filter history
    }
#endif
    if (r->wIndex != 1)
        return true;
    if (r->wValue == 1 && ++session_id == 0)
        ++session_id;
#if defined(KOZA_USB_MIXER) && defined(KOZA_USB_HEADSET)
    if (r->wValue == 1)
        mic_apply();
#endif
#ifdef KOZA_USB_CAPTURE_STATS
    capture_stats_reset(r->wValue == 1 ? session_id : 0);
#endif
#endif
#ifdef KOZA_USB_44100
#ifdef KOZA_USB_SWITCH
    clock_stream(r->wIndex, r->wValue != 0);
#endif
    primed = false;
    if (r->wIndex == 1)
        phase = 0;
#endif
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
#ifdef KOZA_USB_44100
    unsigned frames = bytes / 4;
#ifdef KOZA_USB_CAPTURE
    if (tud_audio_read(stereo, STEREO) != bytes || (frames != 44 && frames != 45) || bytes % 4)
        playback_packet(NULL, 0);
    else
        playback_packet(stereo, frames);
#else
    bool valid = bytes == 176 || bytes == 180;
#ifdef KOZA_USB_SWITCH
    if (clock_48k())
        valid = bytes == 192;
#endif
    if (tud_audio_read(stereo, STEREO) != bytes || !valid || !sending || frames > CAPACITY - count)
        return true;
    for (unsigned i = 0; i < frames; ++i)
        queue[(head + count++) % CAPACITY] =
            (int16_t)(((int32_t)stereo[2 * i] - stereo[2 * i + 1]) / 2);
#endif
#else
    if (tud_audio_read(stereo, STEREO) != STEREO || bytes != STEREO) {
#ifdef KOZA_USB_BRIDGE
        bridge_packet(NULL);
#endif
        return true;
    }
#ifdef KOZA_USB_BRIDGE
    bridge_packet(stereo);
#elif defined(KOZA_USB_HEADSET)
    _Static_assert(sizeof(struct stereo) == 4 && (unsigned)FRAMES == (unsigned)PCM_BLOCK,
                   "PCM16 stereo packet");
    eq_render(&eq, (struct stereo *)(void *)stereo);
    engine_play((const struct stereo *)(const void *)stereo, FRAMES);
#elif !defined(KOZA_USB_CAPTURE)
    if (!sending || count == 3)
        return true;
    int16_t *mono = queue[(head + count) % 3];
    for (unsigned i = 0; i < FRAMES; ++i)
        mono[i] = (int16_t)(((int32_t)stereo[2 * i] - stereo[2 * i + 1]) / 2);
    ++count;
#endif
#endif
    return true;
}

bool tud_audio_tx_done_isr(uint8_t port, uint16_t sent, uint8_t function, uint8_t ep, uint8_t alt) {
    (void)sent;
    if (port || function || ep != IN_EP || alt != 1)
        return false;
#ifdef KOZA_USB_44100
#ifdef KOZA_USB_SWITCH
    int16_t mono[48] = {0};
#else
    int16_t mono[45] = {0};
#endif
    unsigned frames = phase == 9 ? 45 : 44;
#ifdef KOZA_USB_SWITCH
    if (clock_48k())
        frames = 48;
#endif
    // Keep one packet in reserve to absorb the independent host phase.
    bool ready = primed ? count >= frames : count >= 88;
    if (ready)
        for (unsigned i = 0; i < frames; ++i)
            mono[i] = queue[(head + i) % CAPACITY];
    uint16_t bytes = (uint16_t)(frames * sizeof *mono);
    if (tud_audio_write(mono, bytes) != bytes)
        return false;
    phase = (phase + 1) % 10;
    primed = ready;
    if (ready) {
        head = (head + frames) % CAPACITY;
        count -= frames;
    }
    return true;
#elif defined(KOZA_USB_BRIDGE)
    uint16_t status[FRAMES] = {0};
    bridge_report(status);
    return tud_audio_write(status, MONO) == MONO;
#else
#ifdef KOZA_USB_CAPTURE_STATS
    uint32_t report[24] = {0};
    capture_stats_packet(count ? queue[head] : NULL);
    capture_report(report);
    if (tud_audio_write(report, MONO) != MONO) {
        ++capture_stats.rejected;
        return false;
    }
#else
    static const int16_t silence[FRAMES] = {0};
    if (tud_audio_write(count ? queue[head] : silence, MONO) != MONO)
        return false;
#endif
    if (count) {
        head = (head + 1) % 3;
        --count;
    }
    return true;
#endif
}
