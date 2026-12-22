#ifndef KOZA_TUSB_CONFIG_H
#define KOZA_TUSB_CONFIG_H
#define CFG_TUSB_MCU OPT_MCU_NONE
#define CFG_TUSB_OS OPT_OS_NONE
#ifdef KOZA_USB_ENUM
#ifdef KOZA_USB_HS
#define CFG_TUSB_RHPORT0_MODE (OPT_MODE_DEVICE | OPT_MODE_HIGH_SPEED)
#else
#define CFG_TUSB_RHPORT0_MODE (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)
#endif
#ifdef KOZA_USB_TONE
#define CFG_TUD_AUDIO 1
#define CFG_TUD_AUDIO_ENABLE_EP_IN 1
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SZ_MAX 96
#define CFG_TUD_AUDIO_FUNC_1_EP_IN_SW_BUF_SZ 192
#define CFG_TUD_AUDIO_EP_IN_FLOW_CONTROL 0
#ifdef KOZA_USB_DUPLEX
#define CFG_TUD_AUDIO_ENABLE_EP_OUT 1
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SZ_MAX 192
#define CFG_TUD_AUDIO_FUNC_1_EP_OUT_SW_BUF_SZ 192
#endif
#ifdef KOZA_USB_HEADSET
#define CFG_TUD_HID 1             // media keys from the headset button
#define CFG_TUD_HID_EP_BUFSIZE 16 // reports are 2-9 bytes with the ID
#endif
#else
#error "The firmware builds use the audio class: KOZA_USB_TONE"
#endif
#else
#error "Build with the firmware USB modes: KOZA_USB_ENUM and the rest, see CMakeLists.txt"
#endif
#define TUP_USBIP_DWC2
#define TUP_RHPORT_HIGHSPEED 1
#define TUP_DCD_ENDPOINT_MAX 7
#define CFG_TUD_ENDPOINT0_SIZE 64
#define CFG_TUD_DWC2_DMA_ENABLE 1
#endif
