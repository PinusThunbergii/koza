# KZ Acoustics T1: what is known

The one page to read before working on hardware. It covers the KZ T1 headset
(BES3005, Cortex-M4) as Koza has seen it. Each fact links to the run that
established it in the [run journal](journal/README.md). Exact register values
come from the Koza code named next to them.

Tags:

- **T1**: observed on a physical T1. Nearly every run used one unit, through the
  resident loader, with Koza running from RAM.
- **sim**: comes only from host tests or the Unicorn Cortex-M4 model (Renode until 2026-12-22).
- **open**: not established. This covers hypotheses, register names that
  appear only in the code, and readings whose meaning is unknown.

The analog (ISPI) registers, the microphone and output sequences, the RX DMA
and the remaining codec registers are in [codec-interface.md](codec-interface.md).

Register names such as `IFACE`, `ENGINE`, `RATE_CFG` and `PHASE` are Koza code
identifiers. They name what a field is used for, not what it is documented to be.

## Boot and RAM execution

| Fact | Tag |
|---|---|
| Koza runs as returning RAM calls through the factory resident loader, driven by an external lab fixture ([journal](journal/bring-up.md#physical-kz-t1-result--2026-12-16)), and since 2026-12-20 from flash at power-up through the switch in slot B ([standalone-boot.md](standalone-boot.md), [journal](journal/bring-up.md#cold-start-from-flash--2026-12-20)) | **T1** |
| Cold start, read through the entry probe: after a power-up the USB PLL is off (SYS_CLK 0x42, SYS_DIV 0x230), ISPI CR0 is 0x180100 with the PMU selected, PHY 0x01 is 0x58f8, the USB core is unconfigured (GAHBCFG 0, GUSBCFG 0x1400, no B-session valid), PMU 0x32/0x34 are 0x33e3/0x0380 and the codec's analog pages hold other words. The bench loader's values and the order Koza writes them in: [cold.h](../platform/bes3005/boot/cold.h), [port.c](../platform/bes3005/usb/port.c). Page 1 0x6e–0x71 and 0x89 do not take writes | **T1** |
| RAM 0x20026400–0x20026f1f survives a stock boot; 0x20018000–0x200263ff does not. Koza's start trail sits at 0x20026c00, the switch's at 0x20026f00 | **T1** |
| `be57:0238` is Bestechnic's generic id for BES3001SP audio: public reports show it on other brands' USB-C products (Boat Bassheads 100C, Avantree Resolve-C) and a Windows inventory names it "BES 3001SP HiFi Audio". The stock device enumerates as `be57:0238` at 480 Mbit/s with ALSA playback and capture. The loader enumerates as `be57:0101` CDC at 12 Mbit/s ([journal](journal/bring-up.md#physical-kz-t1-result--2026-12-16)) | **T1** |
| The fixture can request a loader reboot. Stock USB audio then returns in about 6.06–6.16 s with no power cycle ([journal](journal/bring-up.md#automatic-return-to-audio--2026-12-16), [journal](journal/usb.md#physical-t1-result-on-2026-12-16)) | **T1** |
| RAM used by tested calls: the call area starts at 0x20006000. DMA probes own 0x20006000–0x20006bff ([journal](journal/codec.md#linked-dma-and-digital-fifo)). USB images are linked at 0x20006400 with length 0x3400, so they end at 0x20009800, and the caller supplies a stack above 0x20009800 ([journal](journal/usb.md#warm-ram-experiment), `enum.ld` (tag `lab-2026-12-22`)). Report words sit at 0x200063F0, 0x200066e0, 0x20006700, 0x20006780 and 0x20007800 depending on the probe ([journal](journal/bring-up.md#gpio4-interrupt-delivery--2026-12-16), [journal](journal/output.md#t1-ram-benchmark-of-the-stereo-renderer)) | **T1** |
| SRAM: the SDK gives BEST3005 160 KB at 0x20000000 in five 32 KB banks; the public BES3001-SP datasheet says 128 KB for that part ([codec-interface.md](codec-interface.md#7-sdk-facts-not-yet-exercised-on-t1-2026-12-18)). Koza's DMA slots at 0x20010000–0x200177ff work on T1, and a write and inverse-write test passed over 0x20000400–0x20005eff and 0x20018000–0x20027fff with the session working afterwards ([journal](journal/codec.md#sram-outside-the-image--2026-12-18)). Which regions the resident loader needs after the session returns is unknown ([journal](journal/bring-up.md#physical-kz-t1-result--2026-12-16)) | **SDK** / **T1** (0x20000400–0x20027fff during a session) / **open** (after return) |
| FPU: the core is a Cortex-M4F with FPv4-SP. In the download loader MVFR0 reads 0x10110021 (single precision, divide, square root), MVFR1 0x11000011, FPCCR 0xc0000078 (automatic and lazy stacking) and CPACR 0x00f00000: the loader has already granted CP10 and CP11. Float code ran there and gave the expected values. Koza builds with `-mfloat-abi=soft` and uses no float ([journal](journal/bring-up.md#fpu-and-fft-timing--2026-12-22)) | **T1** |
| FFT timing in the download loader, code and data at 0x20020000, SysTick at the core clock (about 80 MHz): a plain radix-2 complex FFT takes 90,813 cycles at 256 points and 201,390 at 512 in float, 97,479 and 214,714 in q15. The DWT cycle counter does not count, even with TRCENA set | **T1** |
| SRAM code alias: the same SRAM bytes execute at 0x00200000 + (address − 0x20000000) (checked for 0x2001xxxx and 0x2002xxxx). Code fetched there is faster than from 0x2000xxxx: a two-instruction register loop takes 3 cycles per pass instead of 6, a loop with one SRAM load 10 instead of 12, a float multiply-add chain 10 instead of 14. The 512-point real FFT of `core/rfft.c` takes 58,501 cycles forward and 65,707 inverse from 0x2001xxxx, 47,610 and 53,904 from the alias: about 0.6 ms and 0.7 ms at about 80 MHz | **T1** |
| Koza's code runs at the code alias since 2026-12-23: the image is linked at 0x00206400 and loaded, copied and checked at 0x20006400 (LMA); constants and state stay at 0x2001xxxx, where the USB DMA reads them. The same build that lost OUT packets from 0x2000xxxx served 8,000 a second at every rate from the alias | **T1** |
| On exception entry the FPU registers are saved only if FPCCR (0xe000ef34) has ASPEN and LSPEN set; Koza sets both for the session and restores FPCCR at the end. The value the loader leaves was not read. Before Koza set them, the equalizer on the FPU in the USB interrupt overwrote the spectral suppression's registers in the main loop: with recording and a non-flat preset at 352.8/384 kHz the session ended within seconds; after, 98 s of the whole rate matrix with recording ran clean. That the registers were overwritten is inferred from this, not observed | **T1** |
| TIMER0 is a free-running downcounter read at 0x40004004 ([timer0.h](../platform/bes3005/timer0.h)). It runs at about 15,985 Hz, calibrated to 15,985.11 Hz, which Koza treats as 16 ticks per ms ([journal](journal/bring-up.md#loader-measurements--2026-12-16)) | **T1** |
| The core clock in the loader is about 80 MHz: 5,124,675 SysTick cycles over 1,024 TIMER0 ticks. The DWT counter read zero ([journal](journal/bring-up.md#loader-measurements--2026-12-16)) | **T1** |
| The startup clock is only approximate. 256 SysTick periods with reload 79,999 spanned 4,092–4,138 TIMER0 ticks across sessions ([journal](journal/bring-up.md#returning-systick-test--2026-12-16)) | **T1** |
| The clock tree is unknown. Loader baseline values: CMU offset 0xa4 = 0x202 ([journal](journal/codec.md#evidence)) and 0x400000ac = 0x0a418820, which is checked in `bridge.c` (tag `lab-2026-12-22`). Their meaning, the PLL and the audio-mode clocks are unknown | **open** |
| In the loader, NVIC IRQs 4, 7 and 13 are enabled. A temporary VTOR with a Koza SysTick handler worked in three runs of 320 interrupts each ([journal](journal/bring-up.md#returning-systick-test--2026-12-16)) | **T1** |
| WFI wakes on IRQ9 (GPIO). Deep sleep, power draw and wake latency have not been measured ([journal](journal/bring-up.md#wfi-wake-source--2026-12-16)) | **T1** / **open** |
| (Removed 2026-12-22, tag `lab-2026-12-22`.) The Renode memory map (code at 0x20004000, data at 0x20008000), the 24 MHz SysTick and the 80 MHz `irq_window` model are virtual. Renode time drifts by about 2 ms per minute with reload 23,999 ([journal](journal/bring-up.md#reproduction), [journal](journal/2026-12-16-validation.md#open-timing-issue)) | **sim** |

## GPIO and board

| Fact | Tag |
|---|---|
| GPIO block at 0x40001000. Koza uses offset 0x00 as output data, 0x04 as direction and 0x50 as input level ([io.c](../boards/kz-t1/io.c)). Offsets 0x30–0x4c are used for interrupt setup and acknowledge (`eq_irq.c` (tag `lab-2026-12-22`)) | **T1** |
| The EQ key is GPIO4 and reads low while held, with the pull-up enabled: 250/250 low samples held and 250/250 high released ([journal](journal/bring-up.md#held-and-released-eq-key--gpio-03)). Under the original loader pad setup the input read 0x1C0 and line 4 was low ([journal](journal/bring-up.md#loader-measurements--2026-12-16)) | **T1** |
| The RGB LED is driven active-high: GPIO1 blue, GPIO2 green, GPIO3 red. Readback and a visual check both passed. Only one colour at a time has been tested ([journal](journal/bring-up.md#gpio-output-test-on-kz-t1--2026-12-16), [journal](journal/usb.md#rgb-control-and-eq-mapping)) | **T1** |
| The pad block at 0x4000d000, as written by [pads.c](../boards/kz-t1/pads.c). +0x04 is the mux: 0xffffff in the loader, 0xf0000f for Koza. +0x08 goes from 0x3f to 0x31. +0x2c is the pull-up: 0xc0 in the loader, 0xd0 adds GPIO4. +0x30 is the pull-down: 0, or 0x0e for the LEDs. Koza restores the loader values on exit. Only the GPIO4 pull-up bit is understood; the rest are raw values that worked | **T1** / **open** |
| GPIO4 edges arrive on IRQ9 and wake WFI. One run of three presses produced four IRQs, so the key bounces or has a stray edge. Koza filters it with a 20 ms debounce ([journal](journal/bring-up.md#manual-eq-repeat--2026-12-16-1006)) | **T1** |
| The 20 ms debounce, tap and hold gestures, and LED colours worked through a live USB session ([journal](journal/usb.md#t1-validation-on-2026-12-16)) | **T1** |

## USB

| Fact | Tag |
|---|---|
| The controller is a Synopsys DWC2 at 0x40180000 with internal DMA. The loader runs it at full speed on the FS PHY ([journal](journal/usb.md#evidence-and-assumptions)) | **T1** |
| Values Koza requires at entry, all passed on T1 (`enum.c` (tag `lab-2026-12-22`)): GSNPSID 0x5532400a, GHWCFG2 0x238ed950, GHWCFG3 0x03c8f4e8, GHWCFG4 0xd7f08020, GAHBCFG 0x2f, GUSBCFG 0x40001440, GRXFSIZ 61, GNPTXFSIZ 0x0021003d, GDFIFOCFG 0x03c80400, DCFG and DSTS speed 3 | **T1** |
| The FIFO RAM has 968 words for data and the endpoint information starts at word 968 (GDFIFOCFG). There are seven endpoint numbers including EP0. Koza budgets five IN endpoints including EP0; that limit comes from TinyUSB's reading of the register fields and has not been tested ([journal](journal/usb.md#evidence-and-assumptions), [journal](journal/bring-up.md#loader-measurements--2026-12-16)) | **T1** / **open** |
| Koza uses this duplex FIFO layout: RX 256 words (two 392-byte packets of 384 kHz 32-bit playback); TX0 at 256 (33 words); TX1 at 289 (32); TX2 at 321 (32). Before the hi-res build: RX 128, TX0 at 128, TX1 at 161, TX2 at 193. It is written after each reset or configuration close, and the FIFOs are flushed after it. DTXFSTS1 reads 33 free words in a 32-word TX1 in both layouts ([journal](journal/usb.md#fifo-layout), [duplex.c](../platform/bes3005/usb/duplex.c)). The loader's own EP1 TX FIFO is 32 words at word 94 ([journal](journal/usb.md#koza-tone)) | **T1** |
| Koza takes over the controller warm: it inherits the loader PHY and detaches for 4,000 TIMER0 ticks. Linux configures the device in about 0.53–0.54 s at 12 Mbit/s ([journal](journal/usb.md#physical-t1-result-on-2026-12-16)) | **T1** |
| The chip does high speed: the stock firmware enumerates T1 at 480 Mbit/s (sysfs `speed`, bcdUSB 2.01), and GHWCFG2 0x238ed950 decodes to a UTMI+ high-speed PHY interface (bits 6–7 = 1) beside the dedicated FS PHY (bits 8–9 = 1). The SDK's high-speed path clocks USB from the 60 MHz PLL ([codec-interface.md](codec-interface.md) section on clocks) | **T1** stock; SDK |
| Koza runs at high speed (`headset_hs_dry`, `KOZA_USB_HS`, removed from the build 2026-12-22, tag `lab-images-2026-12-22`): Linux enumerated "Koza Duplex" as a high-speed device and PipeWire played into it for 20 s with 0 underruns and 0 drops, analog and engine without faults. Cold start, VBUS handling and interrupt-driven USB are still untested ([journal](journal/usb.md#high-speed-works--2026-12-20)) | **T1** |
| Koza runs at high speed in the product build, served from the USB interrupt (IRQ 7, the SDK's `USB_IRQn`, with GAHBCFG GINT set), audio every microframe (bInterval 1, 6 frames at 48 kHz), as the stock firmware does. From RAM on T1: 8,000 OUT and 8,000 IN packets per second, 30 s of playback and recording at once with 0 underruns and 0 drops, EP0 reads 20 of 20. One packet per millisecond (bInterval 4) left the core guessing the host's microframe parity, and served from the polling loop one per microframe fell behind ([journal](journal/usb.md#high-speed-in-the-product-build--2026-12-23)) | **T1** |
| After a high-speed session the download loader enumerates at full speed and does not take an address (-71), then the stock firmware starts. Restoring the full-speed PHY, a 250 ms detach and the stock firmware's close (core soft reset, PHY left alone) did not change it. The stock firmware's own FW_UPDATE reboot reaches the loader ([journal](journal/usb.md#high-speed-in-the-product-build--2026-12-23)) | **T1** |
