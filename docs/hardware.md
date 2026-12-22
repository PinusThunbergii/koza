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
| Koza uses this duplex FIFO layout: RX 128 words; TX0 at 128 (33 words); TX1 at 161 (32); TX2 at 193 (32). It is written after each reset or configuration close ([journal](journal/usb.md#fifo-layout), [duplex.c](../platform/bes3005/usb/duplex.c)). The loader's own EP1 TX FIFO is 32 words at word 94 ([journal](journal/usb.md#koza-tone)) | **T1** |
| Koza takes over the controller warm: it inherits the loader PHY and detaches for 4,000 TIMER0 ticks. Linux configures the device in about 0.53–0.54 s at 12 Mbit/s ([journal](journal/usb.md#physical-t1-result-on-2026-12-16)) | **T1** |
| The chip does high speed: the stock firmware enumerates T1 at 480 Mbit/s (sysfs `speed`, bcdUSB 2.01), and GHWCFG2 0x238ed950 decodes to a UTMI+ high-speed PHY interface (bits 6–7 = 1) beside the dedicated FS PHY (bits 8–9 = 1). The SDK's high-speed path clocks USB from the 60 MHz PLL ([codec-interface.md](codec-interface.md) section on clocks) | **T1** stock; SDK |
| Koza runs at high speed (`headset_hs_dry`, `KOZA_USB_HS`, removed from the build 2026-12-22, tag `lab-images-2026-12-22`): Linux enumerated "Koza Duplex" as a high-speed device and PipeWire played into it for 20 s with 0 underruns and 0 drops, analog and engine without faults. Cold start, VBUS handling and interrupt-driven USB are still untested ([journal](journal/usb.md#high-speed-works--2026-12-20)) | **T1** |
| High-speed bring-up, as the stock firmware does it (recovered from its logic, values only). (1) PMU: 0x21 bit 11 (USB digital PHY clock); 0x2c bit 10 off, bits 11 and 14 on (USB11 from vcore); 0x2b bits 4:0 on; 0x0b \|= 0x2700 (USB LDO). Vcore is already at the 1.1 V codes on T1 (PMU 0x13 = 0x33aa, 0x08 = 0x2d7a). (2) Clocks: SYS_DIV 0x400000a8 bit 9 (device mode); PHY 0x18 bit 2 (DCO-960M select); SYS_DIV bits 7:6 = 0; HCLK 0x200, 0x1000 and OCLK 0x4000, 0x4 on; the same bits through ORESET/HRESET set, 2 ticks, clear. No CMU USB PLL and no EN_CLK_USB48M. (3) PHY: 0x01 clear bits 0, 4, 11 then set 1, 2, 13; 0x02 bits 15:10 = 4; 0x05 \|= bit 8; 0x06 \|= bits 13, 14; 0x07 clear bits 11:4; 0x08 low byte = 0x70; 0x09 \|= bits 0, 3; 0x22 clear bits 7:4, set 10, 11; 0x12 = 0x0003; 16 ticks; 0x01 \|= bit 0; 0x18 bit 2 = analog page 1 reg 0x6b bit 9; 0x13 bits 6:3 = 2. From the loader state 0x01 ends at 0x70ef and 0x07 at 0x0008. (4) USB interface block: 0x401c0000 clear bits 25 and 17 (forced PHY suspend), 0x401c0008 clear bit 11 (48 MHz select); 2 ticks. (5) Core: soft reset, GUSBCFG FDMOD, PHYSEL 0, TRDT 5 (bits 4, 17, 18 also set by the stock, they do not read back), soft reset again, DCFG speed 0 | **T1** |
| The ROM loader leaves 0x401c0000 = 0x02020000 (PHY suspend forced) and 0x401c0008 = 0x803f. With bits 25 and 17 still set the DWC2 soft reset never completes on the high-speed clock. Analog page 1 reg 0x6b = 0x0212 (bit 9 set) under the loader and at power-up, so PHY 0x18 bit 2 ends set (0x6444) | **T1** |
| After a session the bench's guard reset the chip without BOOTMODE ATTEMPT, so the power-up path started Koza from flash (marker BBBB). After a high-speed session that full-speed build could not enumerate (descriptor read -32, set address -71) until it gave up and started the stock firmware. With ATTEMPT set before the reset, the stock firmware starts directly after both full- and high-speed sessions ([journal](journal/usb.md#the-device-after-a-session-was-koza-from-flash--2026-12-20)) | **T1** |
| UAC2 duplex: interface 1 is capture on EP 0x81 IN, mono PCM16, 96 bytes per ms. Interface 2 is playback on EP 0x02 OUT, stereo PCM16, 192 bytes per ms. Both are synchronous isochronous. The clock entity has ID 4 ([journal](journal/usb.md#koza-duplex)) | **T1** |
| At 44.1 kHz, OUT packets carry 44 or 45 frames. IN sends nine 88-byte packets and one 90-byte packet per 10 ms ([journal](journal/usb.md#digital-loopback-at-441-khz)) | **T1** |
| Rate switching: a writable UAC2 clock accepts SET_CUR of 44100 or 48000 only while both streams are idle. On T1 the rate went 44.1 → 48 → 44.1 kHz in one enumeration and all 136,200 frames matched ([journal](journal/usb.md#usb-clock-switching-on-t1)). The codec resamplers followed each selection ([journal](journal/codec.md#usb-selected-codec-rates-on-t1)) | **T1** |
| EP0 SETUP re-arm: after a class control write with a data stage, the DWC2 status callback must re-arm SETUP DMA unless a SETUP has already arrived (`DOEPINT_STPKTRX`) ([ep0_status.inc](../platform/bes3005/usb/ep0_status.inc), [journal](journal/usb.md#playback-controls-and-equalizer)). Without it, the Feature Unit profile timed out during enumeration twice ([journal](journal/usb.md#pipewire-and-stream-restart-on-t1-2026-12-17)). With it, the volume and mute targets were applied on T1 ([journal](journal/usb.md#t1-digital-verification-with-controls)). The journal does not say outright that this change fixed the timeouts | **T1** |
| Linux capture needs an explicit `snd_pcm_start`. An implicit start returns EIO, for reasons still unknown ([journal](journal/usb.md#physical-t1-results-on-2026-12-16), [journal](journal/usb.md#capture-only-usb-audio-in)) | **T1** |
| Limit: 30 min of playback through PipeWire, 86,400,000 numbered frames, with no discontinuity at either USB input or completed DMA. At most 3 blocks were pending and the peak phase error was 40 halfwords. The analog output was closed ([journal](journal/usb.md#t1-hardware-result-17-december-2026)) | **T1** |
| Limit: 1 min digital loopback at both rates (2,557,800 and 2,784,000 frames) with 0 mismatches ([journal](journal/usb.md#one-minute-digital-loopback-comparison)) | **T1** |
| With a PipeWire sink monitor attached, playback sometimes jumps by 1,024 frames, the PipeWire quantum. The cause is unknown ([journal](journal/usb.md#five-minute-pipewire-trial-on-one-t1), [journal](journal/usb.md#t1-digital-verification-with-controls)) | **open** |
| The stock firmware advertises USB playback up to 384 kHz. This is stated only in [playback-path.md](playback-path.md#what-the-dac-rate-means) and no journal run backs it | **open** |

## Codec and DMA

### DMA controller

| Fact | Tag |
|---|---|
| The DMA controller is at 0x40130000. Its field layout was guessed from the PL080 layout, which the tests then matched: four-word link nodes (source, destination, next, control) ([journal](journal/codec.md#fixed-dma-check), [journal](journal/codec.md#linked-dma-and-digital-fifo)) | **T1** |
| Offsets used (`dma_lab.h` (tag `lab-2026-12-22`)): 0x08 TC clear, 0x10 error clear, 0x14 raw TC, 0x18 raw error, 0x1c enabled channels, 0x30 global config (0xff1 in the loader). Channel 0 uses 0x100 source, 0x104 destination, 0x108 link, 0x10c control and 0x110 config | **T1** |
| In the loader, the enabled mask reads 0xc0. Leave channels 6 and 7 alone. Koza uses channel 0, and the mask reads 0xc1 while it runs ([journal](journal/codec.md#evidence), `bridge.c` (tag `lab-2026-12-22`)) | **T1** |
| Two channels can run at the same time, one for TX and one for RX, both on the codec FIFO ([journal](journal/codec.md#concurrent-digital-dma-on-t1)) | **T1** |
| TX channel config 0x841 starts a transfer on destination request 1 ([journal](journal/codec.md#evidence), `bridge.c` (tag `lab-2026-12-22`)). RX uses request 0 with config 0x1001 on channel 0, as the SDK lists; koza-headset runs both at once ([codec-interface.md](codec-interface.md#4-dma), [engine.c](../platform/bes3005/engine.c)) | **T1** |
| Control words: 0x84240060 for 96 halfword transfers in PCM16 blocks, and 0x80480000 + count for fixed zero words. The low 12 bits read back the remaining count. A disabled channel can keep its old count, and Koza accepts 0–96 only after a verified disable ([journal](journal/usb.md#pipewire-and-stream-restart-on-t1-2026-12-17)). Field widths follow the PL080 reading | **T1** |
| Several completions can share one raw TC flag, and polling can miss whole laps of the ring ([journal](journal/codec.md#service-delays-and-buffer-ownership)) | **T1** |

### Codec digital block, base 0x40300000

The loader baseline is checked in `dma_silence.c` (tag `lab-2026-12-22`) and `bridge.c` (tag `lab-2026-12-22`).

| Offset | Loader value | What is known | Tag |
|---|---|---|---|
| 0x00 `IFACE` | 0 | TX: 0x21 prefills 4 words, then 0x29 runs. RX: 0x17 moved data; 0x13 moved nothing; 1 → 5 alone switches the status register to 0x20 ([journal](journal/codec.md#continuous-digital-tx), [journal](journal/codec.md#digital-rx-timing-on-t1)). The bit meanings are unknown | **T1** |
| 0x04 `FLUSH` | 0 | Writing 0x02 then 0 flushes the TX FIFO. Writing 0x04 does not ([journal](journal/codec.md#linked-dma-and-digital-fifo)) | **T1** |
| 0x08 `THRESHOLD` | 0x44 | The TX request threshold. Fills before and after a flush: 0x44 gives 4/4, 0x24 gives 6/2, 0x14 gives 7/1, 0x42 gives 4/4 ([journal](journal/codec.md#tx-request-thresholds)) | **T1** |
| 0x14 | 0 | Reads 0 in the loader. Koza names it `RX`. Meaning unknown ([journal](journal/codec.md#evidence)) | **open** |
| 0x18 `TX` status | 0x10 | Reads 0x10 when the FIFO is empty, plus one per queued word. After any RX selection the empty reading becomes 0x20 and stays there until reboot ([journal](journal/codec.md#fifo-behavior-after-rx-selection)) | **T1** |
| 0x1c | – | The FIFO data port and the DMA destination for TX (`dma_silence.c` (tag `lab-2026-12-22`)) | **T1** |
| 0x30 `MODE` | 1 | The bridge writes 5 at stream start and restores 1. Every audible playback used this. Probably the "PCM16 mode" whose absence gave severe distortion ([journal](journal/usb.md#stereo-melody-with-live-microphone-pcm-on-t1)), but the journal never names the offset | **open** |
| 0x3c, 0x40 | 0, 0 | Setting 0x40 to 0x10 made no difference to TX drain, and Koza leaves it at 0 ([journal](journal/codec.md#continuous-digital-tx)) | **T1** |
| 0x48 | 63 | Baseline only. Koza names it `RESET` | **open** |
| 0x80 `ADC` | 0x87c | ADC enable and sidetone. Koza runs the microphone with 0x187f. Clearing bit 11 and writing bits 3–7 made the listener hear their own voice through the codec, with no CPU in the path ([journal](journal/codec.md#codec-sidetone-on-t1--2026-12-18)). The bench SDK reading: bit 0 ADC enable, bits 1–2 channels, bits 3–7 sidetone gain (0 = +36 dB, −2 dB per step, 31 = mute), bit 8 sidetone source, bits 11–12 loop ADC per side (0 = ch0). In 0x187f the sidetone reads ch1, which carries no signal. koza-headset steps codes 31, 15, 12 and 9 (off, +6, +12, +18 dB by that scale) while running, and the listener heard each step ([journal](journal/codec.md#listening-to-volume-and-transparency-levels--device-68-2026-12-18)) | **T1** (audible steps) / **open** (dB scale not measured) |
| 0x84 `ADC0` gain | 8 | Bits 8+ are the ch0 digital gain, 4096 = 0 dB; bit 7 latches it. Koza used 409 (−20 dB). Writing 4096 while running raised the microphone noise floor from 0.75–1.0 to 7–11 PCM16 RMS, ×10 ([journal](journal/codec.md#codec-sidetone-on-t1--2026-12-18)) | **T1** |
| 0x8c `ENGINE` | 0x150200 | 0x150201 makes the FIFO drain; with 0x150200, queued words stay put ([journal](journal/codec.md#continuous-digital-tx)). TX also drained with 0x150207 ([journal](journal/output.md#evidence-needed-before-an-analog-test)) | **T1** |
| 0x90, 0x94, 0x98 | – | DAC digital gain, left and right, latched by writing 0x98 = 0 then 1. Bit 20 of 0x90/0x94 (SDK GAIN_SEL, zero-cross update) reads back with the gain on T1; Koza sets it on every write. The SDK scale is 4096 = 0 dB, signed 20-bit, written negated as the stock firmware does. koza-headset drives it from the USB volume while running; −30 dB from the host read back 0xffff8, and the loudness heard followed the setting ([journal](journal/codec.md#usb-volume-on-the-dac-gain--2026-12-18), [volume.c](../core/volume.c)) | **T1**; scale **SDK** |
| 0xe4 `RATE_CFG` | 0 | Koza writes 14 at start, 7 before a step write and 15 to run. Meaning unknown (`dma_silence.c` (tag `lab-2026-12-22`)) | **T1** (raw) |
| 0xe4 in duplex: RX step changes must toggle bit 8 (SDK ADC_PHASE_UPD: clear, write 0xec, set), not bit 6 (ADC_EN). Toggling bit 6 restarts the RX resampler and leaves about 15 zero samples per update ([journal](journal/codec.md#koza-headset-m1-on-t1--2026-12-18)) | | | **T1** |
| 0xe8 `PHASE` | 0 | The TX resampler step in Q2.30; 0x40000000 is unity. Koza clamps it to 0x3e000000–0x44000000 at 48 kHz and 0x38800000–0x3f000000 at 44.1 kHz ([tx_rate.h](../core/tx_rate.h)). The step can be changed while DMA runs ([journal](journal/codec.md#rate-relative-to-usb)) | **T1** |
| 0xec | 0 | RX resampler step, Q2.30, 0x3e800000 nominal at 48 kHz; changed while running through `ADC_PHASE_UPD` (0xe4 bit 8) without gaps in the capture ([codec-interface.md](codec-interface.md#3-digital-codec-registers-base-0x40300000-beyond-hardwaremd), [rx_rate.h](../core/rx_rate.h)) | **T1** |

### Rates and FIFO behaviour

| Fact | Tag |
|---|---|
| At unity step the codec consumes 92,718–94,872 TX words per 1,000 USB frames (two words per stereo frame), about 46.4–47.4 kHz, and the figure varies between sessions. The physical clock source is unknown ([journal](journal/codec.md#rate-relative-to-usb), [journal](journal/codec.md#hardware-tx-rate-tracking-at-441-and-48-khz)) | **T1** |
| Tracking the TX step against USB SOF every 50 ms holds the error to a few frames at both 44.1 and 48 kHz. A fixed step misses by 343–482 frames per second ([journal](journal/codec.md#hardware-tx-rate-tracking-at-441-and-48-khz)) | **T1** |
| DAC half-band bypass (0x8c bits 11–13) with the TX step divided to match: 0x800 (÷2) shortens the playback path by 0.42–0.44 ms, 0x1800 (÷4) by 0.61–0.71 ms, with no drops. These match the SDK's low-latency 96 and 192 kHz rows. 0x3800 (÷8) adds 25–40 dB above 12 kHz ([journal](journal/codec.md#sidetone-delay-measurement-on-the-table--2026-12-18)) | **T1** |
| DAC digital gain 0x90/0x94 = 0xfffef is −17/4096, about −48 dB by the SDK scale (signed 20-bit, 4096 = 0 dB). Every Koza playback before the USB volume ran this quiet. koza-headset now maps the USB volume to this word below a −24 dB ceiling and writes it while running: −30 dB from the host read back 0xffff8 ([journal](journal/codec.md#usb-volume-on-the-dac-gain--2026-12-18)) | **T1** / SDK |
| The stock volume table (−60…0 dB in 0.5 dB rows) has its own scale: its −59.5 and −47.5 dB rows give the magnitudes 17 and 68, so its 0 dB is a magnitude of about 16,000–16,250, roughly 12 dB above the SDK's 4096 (bench stock model, usbval 49-controls). This T1's stock firmware is patched to cap playback at its −25.5 dB row (usbval `flash_cap.py`, 2026-12-14), a magnitude of about 850–862. koza-headset's ceiling first matched it (852), then went 6 dB above it (1704) at the listener's request | stock |
| After start the TX step strays by up to about 550 ppm and settles in about 9 s ([journal](journal/codec.md#sidetone-delay-measurement-on-the-table--2026-12-18)) | **T1** |
| The hardware RX resampler responds to step changes made during DMA. The 48 kHz nominal step is 125/128 source words per sample in Q30. A larger step slows RX ([journal](journal/codec.md#hardware-rx-rate-control), [rx_rate.h](../core/rx_rate.h)). Its register offset is not in the public tree | **T1** / **open** |
| With both hardware resamplers on, TX and RX advance in step: 1,397/1,397 frames at 44.1 kHz and 1,521/1,521 at 48 kHz per 512 ticks ([journal](journal/codec.md#usb-selected-codec-rates-on-t1)) | **T1** |
| Limit: 100 s of hardware-rate duplex at both rates with no starvation or overrun, and a TX lead of 3,077–3,641 frames ([journal](journal/codec.md#100-second-duplex-tests-on-t1)) | **T1** |
| The TX FIFO holds at least 7 words; the real size is unknown. DMA completion leaves words still queued, so wait for status 0x10 (or 0x20) before shutdown ([journal](journal/codec.md#tx-request-thresholds), [journal](journal/codec.md#continuous-digital-tx)) | **T1** |
| TX and RX work one after the other and at the same time. Nothing tried so far, including flush, interface reselection or digital reset, brings the empty reading back from 0x20 to 0x10 short of a reboot ([journal](journal/codec.md#tx-before-and-after-rx-dma-on-the-same-t1)) | **T1** |
| DMA block sizes that ran: 48 frames (1 ms) for 8,000 blocks with descriptor reuse ([journal](journal/codec.md#reusing-buffers-over-eight-seconds)); 24 frames (0.5 ms) for 56,000 blocks, with at least 26 of 48 TX words left when the next descriptor was published ([journal](journal/codec.md#distinguishing-a-single-tone-from-several-harmonics)); 1,920 frames (40 ms) in the duplex builds ([journal](journal/codec.md#hardware-duplex-at-48-khz)) | **T1** |
| Playback channel order: PCM16 slot 0, bits 15–0, is left; slot 1, bits 31–16, is right ([journal](journal/pcm.md#t1-playback-channel-order)) | **T1** |
| CPU cost: the stereo renderer (synthesis, queue and gain) averages about 130 µs and peaks at 188 µs per 1 ms block at the loader clock, with no USB load ([journal](journal/output.md#t1-ram-benchmark-of-the-stereo-renderer)) | **T1** |

### Analog output and calibration

| Fact | Tag |
|---|---|
| The analog output can be opened and closed, and music plays cleanly at 44.1 and 48 kHz. The opening sequence lives in a private bench adapter, not in this repository ([journal](journal/codec.md#t1-listening-and-rate-changes), [journal](journal/usb.md#first-audible-live-stream-on-the-same-t1)) | **T1** |
| With the output open there is a faint hiss; with it closed there is none. Faint static between phrases at about +12 dB bench gain. The source is unknown and the noise floor has not been measured ([journal](journal/codec.md#silence-with-the-output-open-and-closed), [journal](journal/codec.md#t1-playback-across-stream-reopenings)) | **T1** |
| The PMU sequence, physical mute, output voltage, DC bias and pop transients are all unknown ([journal](journal/output.md#evidence-needed-before-an-analog-test)) | **open** |
| Calibration record: 40 bytes at offset 0x7d000 of the 512 KiB flash archive. Header word 0x0020ba80, version 3 at byte 8, and a CRC-32 over bytes 8–39 stored at byte 4. Two reads matched. The fields are opaque ([journal](journal/output.md#calibration-integrity), [calibration.c](../boards/kz-t1/calibration.c)) | **T1** / **open** |

## Microphone

| Fact | Tag |
|---|---|
| One microphone, captured as one mono ADC stream. It hangs on the cable ([journal](journal/codec.md#microphone-at-normal-cable-distance)). The journals do not name which ADC instance or channel it is | **T1** / **open** |
| The microphone supply register writes were confirmed, and shutdown restores them. The voltage has not been measured ([journal](journal/codec.md#microphone-supply-observation)) | **T1** |
| Input gain is needed. With the gain left unprogrammed (it reads 0 when idle) the ADC returns only zeros. At nominal −20 dB, the gain field reads 409 and the data varies ([journal](journal/codec.md#continuous-receive-and-idle-input-gain), [journal](journal/codec.md#first-varying-adc-data-on-t1)) | **T1** |
| Sample format: signed 20-bit values in the low bits of each 32-bit DMA word. USB gets the top 16 of the 20 bits ([journal](journal/codec.md#hardware-rx-rate-control), [journal](journal/usb.md#capture-only-usb-audio-in)). All 16 values of the low 4 bits occur, so whether they carry signal or noise is unknown ([journal](journal/codec.md#distinguishing-a-single-tone-from-several-harmonics)) | **T1** / **open** |
| Without the hardware RX resampler, the ADC produces about 46.85k words/s, measured over one minute against USB frames ([journal](journal/usb.md#one-minute-diagnostic-comparison-on-t1)) | **T1** |
| The microphone responds to voice: peak-to-peak range rises about 137× while speaking close to it ([journal](journal/codec.md#voice-response-on-t1)). Live capture to Linux works alongside playback for 1 minute with no clipping ([journal](journal/usb.md#one-minute-full-duplex-at-48-khz)) | **T1** |
| At normal cable distance the signal is weak. Speech averaged about 8.5 PCM16 RMS after DC removal ([journal](journal/codec.md#microphone-at-normal-cable-distance)) | **T1** |
| With the RX step updated through ADC_PHASE_UPD and the ch0 gain at 0 dB, the quiet-room floor is 5–12 PCM16 RMS. Earlier floors of 30–60 included the ADC_EN update artefact ([journal](journal/codec.md#koza-headset-m1-on-t1--2026-12-18)) | **T1** |
| The microphone also picks up the headset's own drivers ([journal](journal/usb.md#stereo-melody-with-live-microphone-pcm-on-t1)) | **T1** |

The speech level above was measured with the ch0 gain at −20 dB. At 0 dB it is
ten times higher ([journal](journal/codec.md#codec-sidetone-on-t1--2026-12-18)).

A CPU local monitor mixed the microphone into TX on T1. Listeners noticed
latency, rattle and rustle ([journal](journal/codec.md#faster-response-to-quiet-speech)).
The codec sidetone replaced it, and its code was removed after tag
`lab-2026-12-18`. The tuning history stays in the journal.

## Limits and open questions

- **Boot:** no standalone boot, reset vector or flash image. The SRAM extent and audio-mode clocks are unknown. There is no recovery after a hang without the fixture.
- **USB:** high speed, cold PHY start and IRQ-driven operation are untested. The 1,024-frame jumps under a PipeWire monitor are unexplained. The implicit capture start fails with EIO. Koza has no feedback endpoint; rate matching is done entirely on the device.
- **Codec:** the meanings of IFACE, MODE and RATE_CFG and the exact dB scale of the 0x80 sidetone field are unknown, as are the FIFO capacity, the RX DMA request number and the RX step offset in public code. The 0x10 empty reading cannot be restored after RX without a reboot.
- **Analog:** no power or mute sequence in this repository. Pops, DC and the noise floor are unmeasured. The calibration fields are opaque.
- **Microphone:** the ADC instance, the analog gain meaning, whether the low 4 bits are real, frequency response and end-to-end latency are all unknown. The codec sidetone works and the listener finds its delay unpleasant, with or without the DAC half-band bypass. Its absolute delay could not be measured on the bench; an earbud at the microphone howls at 5.6–5.75 kHz from −12 dB ([journal](journal/codec.md#sidetone-delay-measurement-on-the-table--2026-12-18)).
- **Sample size:** almost every result comes from one unit. Listening checks are subjective and single-trial.
