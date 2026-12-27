# T1 codec, analog and DMA interface

Interface notes for USB duplex audio on the KZ T1 (BES3005; the vendor SDK
builds it as `CHIP=best3001 CHIP_SUBTYPE=best3005`). They are the input for
Koza's own codec code, written under [ADR 0002](adr/0002-sdk-on-the-bench.md):
facts only, no code, origin named. This page adds to
[hardware.md](hardware.md) and does not repeat it.

Citations of the form `NN-name` refer to the private bench notes
(`usbval/docs/NN-*.md`), which hold the run records. They stay outside this
repository.

Tags:

- **T1**: read back or heard on one T1 through the loader. The citation names
  the private bench note `usbval/docs/NN-*.md` (section) that reports the run.
- **SDK**: meaning taken only from the BES3001 SDK headers or drivers. Nothing
  on T1 confirms it.
- **open**: not established.
- **stock**: the bench took the value from a model of the stock firmware. This
  is its origin only. A T1 tag on the same row says what the board later
  confirmed.

Ticks are TIMER0 ticks (about 16 per ms, see hardware.md). "Settle" means a
data barrier followed by about 500 no-op cycles. The bench issues one after
every digital codec write unless the row says otherwise.

The reference sequence is the bench image `trio` (48 and 44.1 kHz duplex, USB
PCM to the DAC, microphone powered, output opened per phrase). Where it is
built from earlier probes, those probes are cited.

## 1. ISPI: analog register access

| Fact | Tag |
|---|---|
| ISPI controller at 0x40008000, laid out as a PL022-style SSP: +0x00 CR0, +0x04 CR1, +0x08 DR, +0x0c SR, +0x10 CPSR, +0x14 IMSC, +0x18 RIS, +0x1c MIS, +0x24 DMACR | SDK |
| Loader state the bench requires at entry: CR0 = 0x180300, CR1 = 0x30a, CPSR = 2, IMSC = 0, MIS = 0, DMACR = 0. SR reads 7 (one stale word in the RX FIFO) or 3. Before the first frame RIS reads 0xa; after the stale word is drained, SR reads 3 and RIS reads 8 (20-ispi) | T1 |
| CR0 = 0x180300 gives a data size field of 0x18 (25-bit frames) and SCR = 3. The SDK configures ISPI for 25-bit frames at 6.5 MHz | SDK; clock open |
| SR bits: 0 TFE, 1 TNF, 2 RNE, 3 RFF, 4 BSY. "Idle" means (SR & 0x13) == 3 | SDK; T1 |
| Device select is CR1, written whole: 0x20a = PMU (SDK CS 0), 0x28a = analog/codec (CS 1), 0x30a = USB PHY (CS 2). The CS field is CR1 bits 7–8. Wait for idle before writing CR1 and read it back | T1 (values); SDK (field) |
| The loader leaves CR1 at 0x30a (PHY). The bench restores 0x30a before returning | T1 |
| Read frame word: `(1 << 24) | (reg << 16)`. Write frame word: `(reg << 16) | value16`. These are the SDK's `ANA_READ_CMD` and `ANA_WRITE_CMD`. Write the word to DR | SDK; T1 |
| Every frame returns one word, writes included. The bench waits for SR == 7, then reads DR. For reads that word is the value: the upper 16 bits read 0, because the bench compares all 32 bits. For writes the bench stores the word and does not check it | T1 |
| Before each frame the bench requires CR0 == 0x180300, CR1 == the selected device, DMACR == 0 and SR == 3. After it reads the response it requires idle and SR == 3 | T1 |
| Drain: wait for idle, read DR while RNE is set (at most 8 reads), then require SR == 3. The bench drains before every page select and before every PMU write | T1 |
| Waits are bounded loops. Idle: 4096 polls. Response: 4096 polls | T1 |
| Bus check: on device 0x30a, read PHY register 0x01 → 0x58f9 and 0x07 → 0x0088. The bench runs it at entry, before the analog phase and at exit | T1 (20-ispi) |
| One read frame completes within one TIMER0 tick (27-ispi-immediate) | T1 |
| Analog pages: register 0x60 of device 0x28a selects the page. 0xa000 is page 0 and 0xa010 is page 1. The bench writes it as frame 0x60a000 or 0x60a010. The SDK writes the same values. The SDK's PMU page register is 0x00, which the bench never uses | T1; SDK |
| Page check after page 0: 0x62 == 0x10ea and 0x69 == 0x0100. After page 1: 0x62 == 0x70fd, 0x65 == 0x02a5 and 0x68 == 0xa600. Page 0 register 0x82 reads 0x0000 and page 1 0x82 reads 0x0000 at baseline, so 0x82 alone cannot tell the pages apart (21-ispi-page) | T1 |
| SDK address notation: 0x1PRR = device 1, page P, register RR. Bench and usbval notes use the same notation: 0x1086 is page 0 register 0x86, and 0x1182 is page 1 register 0x82. PMU registers are written 0x0029 and 0x002a | SDK; T1 |
| After a page 1 access the bench always returns to page 0 and repeats the page 0 check. The output-gate writes made during streaming (frames 0x868c10 and 0x868c00) select no page. They rely on page 0 having been left selected | T1 |
| Page 1 0x66 drifts between sessions (0x304a–0x3056; 24-ispi-retention, 25-ispi-edge, 35-mute). The bench checks only (value & 0xf001) == 0x3000, then compares the whole word before and after a run. SDK REG166 has DCO_FINE_TUN_CODE in bits 1–11 and FINE_TUN_SEL in bits 12–14, which fits the drift | T1; SDK (medium confidence) |

## 2. Analog and PMU registers touched

"Loader" is the value read in the loader after stock firmware ran. Page 0
and page 1 registers are on device 0x28a; 0x29 and 0x2a are on device 0x20a.

| Register | Loader | Bench writes (phase) | Readback and notes | SDK meaning (confidence) |
|---|---|---|---|---|
| PMU 0x29 | 0x016e | 0x3154 (mic on), 0x0014 (mic off) | Reads 0x3154, then 0x0014 twice after off. The loader value comes back only after the stock firmware runs again; the bench never writes 0x016e (53-mic-supply). Origin of both written values: stock | `PMU_REG_MIC_BIAS_A`: bit 13 BIASA_EN, bit 12 ENLPF, bits 10–11 LPFSEL, bits 5–9 VSEL, bits 1–4 MIC_LDO_RES (high) |
| PMU 0x2a | 0x0164 | 0x0010 (mic on), 0x0000 (mic off) | Reads 0x0010, then 0x0000. Same restore note as 0x29 | `PMU_REG_MIC_BIAS_B`: bit 4 MIC_LDO_EN, bit 3 LDO_PULLDOWN, bit 13 BIASB_EN (high). The SDK enum also gives 0x2A a second name, USB_PIN_CFG |
| p0 0x62 | 0x10ea | 0x10ea (start step 9, same value) | Used as the page 0 marker | REG62 (low). Stock model: bit 12 set at calibration, bits 1–2 depend on sample rate (17-stock-transitions) |
| p0 0x65 | 0x0009 | 0x00f9 (start), 0x0009 (stop) | T1 readback 0x00f9 (24-ispi-retention). In the stock model the channel mask selects bits 4–7: mask 1 gives 0x0059, mask 2 0x00a9, mask 3 0x00f9 (26-ispi-delay). Only mask 3 ran on T1 in full cycles | REG65 TX PA enables (low): the SDK names bits 4–7 S2PA, S2PA_DR, S3PA, S3PA_DR, which does not match the per-channel split |
| p0 0x66 | 0x0094 | 0x0094 (start step 4), 0x0194 (start step 7), 0x0094 (stop, twice) | Reads 0x0194 32 ticks after step 7 (28-ispi-masks, 29-ispi-full) | REG66 (low): bit 8 is the LSB of PGA1A_GAIN, which is implausible for an output step |
| p0 0x68 | 0x1900 | 0x1d00 (start step 1), 0x1900 (last stop step) | Reads 0x1d00 after 16 ticks (23-ispi-step). Stock model: the low 10 bits of 0x68 and 0x69 hold calibration (256 on this unit) | REG068 (low): bit 10 falls in TX_EAR_SOFTSTART (bits 10–15), but the SDK's low bits do not hold calibration |
| p0 0x69 | 0x0100 | none | Page 0 marker | REG069 (low) |
| p0 0x82 | 0x0000 | none | Must read 0 at entry and exit | none |
| p0 0x86 | 0x8c00 | 0x8c00 (start step 8, same value); 0x8c10 opens the output; 0x8c00 closes it and is stop step 4 | Bit 4 is the output gate. Closed is 0x8c00 and open is 0x8c10. The bench checks 0x8c00 before every start write, before the mic and DMA phases, before opening and after closing. Origin of bit 4: stock (15-output, 35-mute, 43-stock-usb-gate). Audible on T1 (41-meter, 44-dpair, 74-clock-switch) | none in SDK |
| p0 0x88 | 0x078f | 0x078f (start step 10, same value) | Confirmed by readback | none |
| p0 0x89 | 0x8000 | 0x8000 (start step 5, same value) | Stock model: bits 4–11 hold signed calibration, zero on this unit (16-stock-output, 20-ispi) | none |
| p1 0x82 | 0x0000 or 0x8000 | 0x8001 (start step 2), 0x80c1 (start step 6), then stop writes (bit 15 of the pre-stop read) \| 0x0001, then that bit \| 0x0000 | Bit 15 reads differently from what was written, and it flips on every full cycle (§5e). Low bits read 0x0001 after step 2 and 0x00c1 after step 6. Stock model: mask 1 writes 0x8041, mask 2 0x8081 (26-ispi-delay) | none (SDK page 1 definitions stop at 0x75) |
| p1 0x73 | 0x0c78 | 0x0c79 (mic analog on), 0x0c78 (off) | Origin: stock model (52-mic-baseline). T1 readback (54-mic-capture) | SDK REG173 is a read-only DCO debug register. That contradicts a writable bit 0, so the SDK name does not apply |
| p1 0x79 | 0x00a0 | 0x08a0 (mic analog on), 0x00a0 (off) | Origin: stock. T1 readback (54-mic-capture) | none |
| p1 0x83 | 0x1c00 | none (checked before and after) | Stock model leaves it at 0x1c00 (52-mic-baseline) | none |

Page 1 0x62 (0x70fd), 0x65 (0x02a5) and 0x68 (0xa600) are read only, as page
markers.

## 3. Digital codec registers (base 0x40300000) beyond hardware.md

SDK names come from `reg_codec_best3001.h`. The SDK has no CHIP_BEST3005
branch for the codec, so every SDK reading is unverified for BES3005.

| Offset | SDK name | Bench values and order | What T1 shows / SDK meaning | Tag |
|---|---|---|---|---|
| 0x00 | CONFIG | RX alone: 0x05 → 0x17. Duplex: 0x17 → 0x37 (TX prefill) → 0x3f (both running) → 0. hardware.md lists the TX-only values 0x21 and 0x29 | The SDK header names bit 0 IF_EN, 1 ADC_EN, 2 ADC_CH0, 3 ADC_CH1, 4 DAC_EN, 5 DMACTRL_RX and 6 DMACTRL_TX. T1 behaviour fits that list moved down one place above bit 2, with no ADC_CH1: 3 = DAC enable (0x21 → 0x29 runs TX), 4 = RX DMA request (0x13 moved nothing; with bit 2, 0x17 moved data), 5 = TX DMA request (0x21 prefills). The SDK start order is the same: flush, DMA request, short delay, DAC enable. The bench adds bit 0 because the stock init sets it (38-rx-dma) | SDK header contradicted; mapping open |
| 0x04 | FIFO_FLUSH | 0x01 then 0 flushes RX (before and after RX selection, and at stop). 0x02 then 0 flushes TX at stop. 0x03 then 0 was tried in a variant | The SDK puts TX at bit 2 and RX ch0/ch1 at bits 0/1. T1 matches the one-place shift: 0x02 flushes TX, 0x04 does not (hardware.md) | T1; SDK contradicted |
| 0x08 | FIFO_THRESHOLD | not written | Loader 0x44: TX field bits 4–7 = 4, RX field bits 0–3 = 4 | SDK |
| 0x14 | FIFO_RX_COUNT | read only | 0 at baseline; 8 after RX DMA ran (38-rx-dma) | T1; SDK name |
| 0x18 | FIFO_TX_COUNT | read only | Reads 0x24 after the duplex TX prefill (empty value 0x20 plus 4). The bench requires 0x10 at entry and accepts 0x20 after RX | T1 |
| 0x30 | DAC_MODE | 9 (dual, 24-bit: 32-bit DMA words, sample in bits 23–0) before either DMA channel starts since the hi-res build; 5 before it; 1 at stop, written only when both channels are idle and 0x8c = OFF | SDK: bit 0 DUAL_CHANNEL, bit 1 EXCHANGE_LR, bit 2 16BITS, bit 3 24BITS, bit 4 32BITS, bit 5 USB_24BITS. On T1, 16-bit DMA with 1 left in place gave severe distortion and 5 played cleanly (66-duet). This answers the `MODE` row in hardware.md. Mode 9 played every rate and format on T1 (2026-12-23) | T1; SDK |
| 0x3c, 0x40 | SYNC_CFG, REG32B_040 (CLK_CFG) | not written; must read 0 | Stock model sets 0x20200 and 0x1f, which the bench does not copy (43-stock-usb-gate) | SDK; stock |
| 0x48 | SOFT_RSTN | Loader 63. In RX start: 61, read back, 63, read back; then after IF = 0x17: 56, read back at once (no settle), 63. At stop: 63 | SDK: bits 0–1 ADC_ANA, 2–4 ADC, 5 DAC, 6 RS, 7 IIR; 0 = held in reset. 61 clears bit 1 and 56 clears bits 0–2. Stock instead pulses bit 3 (0x3f → 0x37 → 0x3f) when the output opens and stops; the bench does not (43-stock-usb-gate). In the stock code the DAC start pulses bit 3, then sets DRE_EN on 0xd0 and 0xd8, then the 0x8c channel bits and DAC_EN; the ADC start pulses bits 0–2 instead. So bit 3 resets the DAC. Koza does not pulse it: with the pulse before the DAC start, DRE during playback sounded the same (T1, 2026-12-26) | T1 (readback); SDK |
| 0x80 | ADC_CFG | 0x87c → 0x87d (before IF = 5) → 0x187f (start, after TX prefill) → 0x187e (stop) → 0x87c | Values and SDK bits are in hardware.md. Origin of 0x187f and 0x187e: stock model (37-adc-window). The sidetone variant writes bits 3–7 and clears bit 11 only inside the window (hardware.md) | T1 |
| 0x84 | ADC0_CFG | Loader 8. On: 0x19908, read back; 0x19988, read back. Off: 8, 0x88, 8, each read back. The bench requires 8 at entry | SDK: gain bits 8–27 (format 8.12, 4096 = 1.0), bit 7 GAIN_SEL, bits 2–3 DOWN_SEL. 409 = −20 dB in the stock table (55-mic-long). T1: 0x19988 held during capture (56-mic-gain) | T1; stock (409) |
| 0x8c | DAC_CFG | OFF (0x150200) → OFF + 7 for duplex; OFF at stop | OFF + 7 sets SDK bits 0 DAC_EN, 1 CH1_EN and 2 CH0_EN. Every audible run used OFF + 7; Koza's bridge uses OFF + 1. Stock sets bits 4, 6, 7 one at a time, then waits 80 ticks before opening the gate. The bench writes 7 in one step. SDK decode of OFF: bits 14–16 UP_SEL = 4 (bypass), bits 17–18 OSR_SEL = 2, bits 20–24 SIN1K_STEP = 1, bits 3–9 dither gain 0x40. Rates above 48 kHz, as the SDK sets them and Koza writes them (`rate_config`, [engine.c](../platform/bes3005/engine.c)): OSR_SEL 2 at 44.1/48 kHz, 1 at 88.2/96, 0 at 176.4/192 and 352.8/384; bit 11 (HBF3 bypass) set only at 352.8/384. The codec clock stays 24 MHz; the TX step (0xe8) is the 48 or 44.1 kHz step of the family divided by the ratio 1, 2, 4 or 8. All 24 rate and format combinations played on T1 with no underruns (2026-12-23) | T1; SDK |
| 0x90, 0x94 | DAC0_GAIN_CFG, DAC1_GAIN_CFG | 0xfffef each (trio). Variant `plus12`: 0xfffbc. Both 0 at stop | SDK: 20-bit gain, bit 20 GAIN_SEL (zero-cross). The stock model writes the gain negated, so 0xfffef is −17 and 0xfffbc is −68 as signed 20-bit values; in the stock table they are the −59.5 dB and −47.5 dB steps (16-stock-output, 49-controls). Stock also sets bit 20; the bench does not | T1 (readback, audible); stock (scale) |
| 0x98 | DAC_GAIN_CFG | Set gains: 0x18 → write 0x90/0x94 → 0x19 (bits 3–4 kept set, as the stock firmware does). Reset: 0, then 0x90 = 0x94 = 0, then 1, then 0. Each step read back | SDK bit 0 GAIN_UPDATE: a rising edge applies both channels | T1; SDK |
| 0xc8, 0xcc | ADC1_DRE_CFG0, ADC1_DRE_CFG1 | 0xf000 → 0x8f514 while active → 0xf000 | Origin: stock model plus this unit's calibration (39-first-burst) | stock; SDK name |
| 0xd0, 0xd8 | DAC0_DRE_CFG0, DAC1_DRE_CFG0 | 0 → 0x10000808 (calibration step) → bit 0 set on 0xd0 first, checked, then on 0xd8 (0x10000809) → bit 0 cleared after stop → 0 | SDK bit 0 DRE_EN. With bit 0 set, opening and closing the gate gave no audible click in two listening runs (44-dpair). Stock also sets and clears it around the gate (43-stock-usb-gate). Stock keeps it set from before the DAC start until after the gate closes, and Koza does the same. With it set, a pure tone's decay has a short burst of hiss on both firmwares (T1, by ear, 2026-12-26) | T1; stock |
| 0xd4, 0xdc | DAC0_DRE_CFG1, DAC1_DRE_CFG1 | 0 → 0x3000 → 0 | SDK: WINDOW bits 11+, AMP_HIGH bits 0–10. Origin: stock | stock |
| 0xe4 | RSPL_CFG | Start: 0x8e → 0xce (RX) → 0xcf (TX). TX step change: 0xc7, write 0xe8, 0xcf. RX step change: clear bit 8, write 0xec, set bit 8 (koza-headset, T1 device 86). The bench sequence 0x8f, write 0xec, 0xcf clears ADC_EN and leaves zeros in the capture at every update. Stop: 0. hardware.md lists Koza's TX-only 14/7/15 | SDK: bit 0 DAC_EN, 1 DAC_L_EN, 2 DAC_R_EN, 3 DAC_PHASE_UPD, 6 ADC_EN, 7 ADC_DUAL_CH, 8 ADC_PHASE_UPD. The TX update toggles bit 3 as the SDK does. The RX update toggles bit 6, the SDK's ADC_EN, and never uses bit 8. Both updates took effect while DMA ran (71-rx-rate, 74-clock-switch) | T1; SDK partly contradicted |
| 0xe8 | RSPL_DAC_PHASE_INC | TX step, Q2.30. trio: 0x3c361134 at 44.1 kHz and 0x4189374c at 48 kHz, then tracked inside TX_MIN..TX_MAX ([tx_rate.h](../core/tx_rate.h)). 0 at stop | The struct names 0xe8 as DAC and 0xec as ADC; the per-register comments swap them. T1 follows the struct | T1 |
| 0xec | RSPL_ADC_PHASE_INC | RX step, Q2.30: 0x3e800000 at 48 kHz, 0x4406f74b at 44.1 kHz, then tracked inside ±26 trim steps ([rx_rate.h](../core/rx_rate.h)). Written before the TX step at start; 0 at stop | This is the RX step offset that hardware.md calls missing from public code | T1 |
| 0x160, 0x188 | DAC_DRE_GAIN_STEP_01 / beyond struct | not written; must read 0x22e4800 both before and during the run | Stock model: the low 14 bits come from the calibration record (16-stock-output) | T1 (readback); stock |
| 0x17c, 0x1a4 | DAC_DRE_GAIN_STEP_EF / beyond struct | 0x74ddacc → 0x63f5acc → 0x74ddacc | Stock model: bits 14–27 come from the calibration record | stock |
| 0x1a8, 0x1c8 | beyond struct | 0 → 2444 and 6101 (0x098c, 0x17d5) → 0 | Stock model: low 16 bits from calibration +0x18 and +0x1c | stock |
| 0x1c4, 0x1e4 | beyond struct | 0 → 1091 << 16 and 8408 << 16 (0x04430000, 0x20d80000) → 0 | Stock model: bits 16–31 from calibration +0x18 and +0x1c | stock |
| 0x180, 0x184 | beyond struct | not written; must read 0 | Stock clears the low 19 bits | stock |

The calibration-derived words above (0xc8–0xdc, 0x17c, 0x1a4–0x1e4) are this
unit's values, which the bench hard-codes. It writes them all at once with
one settle, then checks every one. It restores them only after all shutdown
checks pass: gate closed, digital path quiet, enabled mask 0xc0, channel 0
registers zero and the remaining count zero. Stock loads them from the
40-byte record (hardware.md). With an invalid record, stock runs
self-calibration, which nobody has tested. The usbval note advises keeping
the output off in that case (17-stock-transitions).

## 4. DMA

hardware.md already states the PL080-style layout, the four-word link node
and the TX config 0x841.

| Fact | Tag |
|---|---|
| RX request number is 0. RX config is 0x1001: EN, SRCPERIPH 0, TRANSFERTYPE 2 (peripheral to memory). The SDK lists request 0 = codec RX and request 1 = codec TX, both on FIFO 0x4030001c | T1 (data received: 38-rx-dma, 57-mic-voice); SDK |
| SDK config bits: 0 EN, 1–5 SRCPERIPH, 6–10 DSTPERIPH, 11–13 TRANSFERTYPE, 14 ERR mask, 15 TC mask, 16 LOCK, 17 ACTIVE, 18 HALT. Control bits: 0–11 size, 12–14 SBSIZE, 15–17 DBSIZE, 18–20 SWIDTH, 21–23 DWIDTH (0 byte, 1 halfword, 2 word), 26 SI, 27 DI, 31 TC IRQ | SDK |
| In duplex, RX uses channel 0 (0x40130100–0x110) and TX uses channel 1 (0x40130120 source, 0x124 destination, 0x128 link, 0x12c control, 0x130 config). The enabled mask reads 0xc1 with RX only and 0xc3 with both. Clear channel 1 TC and error by writing 2 to +0x08 and +0x10 | T1 (60-dual-dma) |
| RX descriptor: source 0x4030001c, destination a RAM slot, control 0x08480000 + 1920 (32-bit to 32-bit, destination increment, 1920 words = 40 ms at 48 kHz). The last node adds 0x80000000. Words are 20-bit samples in bits 0–19 (hardware.md) | T1 |
| TX descriptor: destination 0x4030001c. With USB data: source a PCM slot, control 0x04240f00 (16-bit, source increment, 3840 halfwords = 1920 stereo frames). Before data arrives: source a fixed zero word, control 0x00240000 + 2 × 1920 (16-bit, no increment). The last node adds 0x80000000 | T1 |
| A TC flag is raised only by the terminal node. The bench follows progress through the link register (+0x108 or +0x128) and keeps a 127-node ring extended ahead of the hardware. To extend: write the new terminal node in full (link 0, control with 0x80000000); barrier; replace the previous tail's control with the version without 0x80000000; write its link; barrier. Never touch a node within 4 of the active one | T1 (64-duplex-flow, 72-duplex-rate) |
| A data slot is rewritten (source and control) only for a node the hardware has not yet fetched, and only if that node still holds the zero source and the zero control | T1 |
| Readbacks: before enable, the control register may read the programmed word or the word with count 0. After channel 1 is enabled (0x841), config reads 0x841 or 0x20841 (bit 17 ACTIVE). After the TX prefill, control reads the programmed word minus 4. At the end: channel 0 control reads 0x88480000 and link 0; channel 1 config reads 0x840, link 0 and control 0x80000000 \| (TX control without the count). Raw TC reads 3 | T1 |
| The baseline also requires 0x40130210 == 0 and global config 0xff1 (also checked by `dma_lab.h` (tag `lab-2026-12-22`)) | T1 |

### Starting TX and RX together (trio)

1. Build both rings. Set 0x30 = 5 and read it back.
2. Load channel 0 (RX) source, destination, link and control. Check them, require config 0, then write config 0x1001. Require config 0x1001, enabled mask 0xc1, and no raw TC or error.
3. Resamplers: 0x0e4, 0x0e8 and 0x0ec must read 0. Write 0xec (RX step), then 0xe8 (TX step), and read both back. Then 0xe4 = 0x8e, then 0xce, each read back.
4. ADC path: 0x48 = 61, then 63; 0x80 = 0x87d; 0x00 = 5; RX flush (0x04 = 1, then 0) and require 0x04 == 0; 0x00 = 0x17; 0x48 = 56 (read back at once), then 63. Every step is read back.
5. Require channel 1 all zero, mask 0xc1, 0x8c = OFF and gains 0. Load channel 1 and write config 0x841. Require 0x841 or 0x20841, and mask 0xc3.
6. 0x00 = 0x37. Require channel 1 control = programmed − 4 and the link unchanged.
7. 0xe4 = 0xcf (TX resampler on), read back.
8. 0x8c = OFF + 7, plus bits 30–31 (stock). Require 0x00 == 0x37 (55), 0x18 == 0x24 (36), and 0x86 == 0x8c00. Then 0x98 = 0x18, 0x90 = 0x94 = the gain, 0x98 = 0x19.
9. 0x80 = 0x187f, then 0x00 = 0x3f. Require 0x84 to still hold 0x19988.

T1: 72-duplex-rate (48 kHz, 8 s and 60 s, output closed), 73-duplex-441,
74-clock-switch (trio).

## 5. Ordered sequences

### (a) Output open, up to audible

| # | Action | Wait | Check | T1 |
|---|---|---|---|---|
| 0 | Entry checks (§6) | | | |
| 1 | PMU on: select 0x20a; 0x29 = 0x3154; drain; 0x2a = 0x0010 | 16 | Read 0x29 and 0x2a: 0x3154 and 0x0010; PHY bus check; digital baseline | 53-mic-supply |
| 2 | Write the calibration-derived digital words (§3) | settle | All read back | 39-first-burst |
| 3 | Select 0x28a, page 1. Read p1 0x82 (must be 0x0000 or 0x8000; keep it as BASE82). Read p1 0x66 ((v & 0xf001) == 0x3000) | | | 29-ispi-full |
| 4 | Start writes, each with its page selected and checked, the digital path quiet (0x00 = 0, 0x8c = OFF, gains 0), and, except for p1 0x82, 0x86 == 0x8c00 before writing: p0 0x68 = 0x1d00 (16); p1 0x82 = 0x8001 (16); p0 0x65 = 0x00f9; p0 0x66 = 0x0094; p0 0x89 = 0x8000; p1 0x82 = 0x80c1 (16); p0 0x66 = 0x0194 (32); p0 0x86 = 0x8c00; p0 0x62 = 0x10ea; p0 0x88 = 0x078f (16) | per step, measured ≥ the step's ticks and < 160 | Read back every register after its wait. p1 0x82 must read (word & 0x7fff) \| BASE82 | 29-ispi-full, 30-ispi-muted |
| 5 | Microphone analog (c), then ADC gain | | | |
| 6 | 0xd0 bit 0, then 0xd8 bit 0 | settle | 0xd0 = 0x10000809 while 0xd8 = 0x10000808, then both 0x10000809 | 44-dpair |
| 7 | Duplex digital start (§4) | | | 72-duplex-rate |
| 8 | Wait until at least 2 full 1920-frame TX blocks of USB PCM have passed the checks, with fewer than 18000 input frames. Require 0x86 == 0x8c00, mode 5, OFF + 7, gains 0xfffef, latch 1 and both DRE words with bit 0 | ≈ 2 blocks | | 74-clock-switch |
| 9 | Frame 0x868c10 (page 0 already selected) | | p0 0x86 == 0x8c10 | Heard: 66-duet (22 → 25), 73-duplex-441 (58 → 61), 74-clock-switch (listen 73 → 76, trio 84 and 87) |

Stock origin: steps 1–4 and the gate bit. The stock waits come from the
model. Stock requests the gate 80 ticks after 0x8c bits are set; the bench
waits for PCM blocks instead.

### (b) Output close

| # | Action | Check | T1 |
|---|---|---|---|
| 1 | At block 45 of the phrase, on a stream fault, or when the run ends: drain, frame 0x868c00. Up to 3 tries | p0 0x86 == 0x8c00 | All listening runs; a closed gate gives no audible click (41-meter) |
| 2 | Leave DMA running on silence until the chain ends. Raw TC == 3 | | 72-duplex-rate |
| 3 | Gain reset: 0x98 = 0; 0x90 = 0x94 = 0; 0x98 = 1; 0x98 = 0 | all read back as 0 | 34-gain-dma |
| 4 | TX stop: 0x00 = 0; channel 1 config = 0; 0x8c = OFF | mask bit 1 clear, config 0 | 60-dual-dma |
| 5 | Clear channel 1 TC and error (write 2); zero channel 1 link, control, destination and source | all zero | |
| 6 | RX stop (d, steps 1–5). At its end, 0x30 = 1, written only if channel 0 is disabled, the mask is 0xc0, channel 1 is clear and 0x8c = OFF | | 66-duet |
| 7 | TX flush: 0x04 = 2, then 0 | | |
| 8 | 0xd0 and 0xd8: clear bit 0. Require 0x00 == 0, 0x8c == OFF, channel 1 clear, 0x110 config 0 and mask 0xc0 | both read 0x10000808 | 44-dpair |
| 9 | 0x18 must read 0x20 (empty after RX) | | 51-mic-rx |

### (c) Microphone open

| # | Action | Wait | Check | T1 |
|---|---|---|---|---|
| 1 | PMU on (a1) | 16 | | 53-mic-supply |
| 2 | Common analog start (a3–a4) | | | 54-mic-capture |
| 3 | Page 1: require 0x83 == 0x1c00, 0x73 == 0x0c78, 0x79 == 0x00a0, and the digital baseline | | | 54-mic-capture |
| 4 | p1 0x73 = 0x0c79 | 16 | read back | 54-mic-capture |
| 5 | p1 0x79 = 0x08a0; select page 0 | | read back; p0 0x86 == 0x8c00 | 54-mic-capture |
| 6 | | 160 | | 54-mic-capture |
| 7 | 0x84: require 8; write 0x19908, then 0x19988 | settle | read back each | 56-mic-gain |
| 8 | RX DMA and ADC start (§4 steps 2–4 and 9) | | | 57-mic-voice, 60-dual-dma |

Origin: stock, for the PMU and page 1 values (52-mic-baseline). Voice
response, USB capture and duplex were confirmed on T1 (57-mic-voice,
58-mic-usb, 72-duplex-rate).

### (d) Microphone close

| # | Action | Check | T1 |
|---|---|---|---|
| 1 | 0x00 = 0 | | 57-mic-voice |
| 2 | Channel 0 config = 0. Clear TC and error bit 0; zero link, control, source and destination | mask bit 0 clear, config 0 | |
| 3 | Resamplers: require 0x00, channel 0 config and channel 1 config all 0, and 0xe4 & ~0xcf == 0. Write 0xe4 = 0, then 0xe8 = 0xec = 0 | all read back 0 | 72-duplex-rate |
| 4 | 0x48 = 63; 0x80 = 0x187e, read back; 0x80 = 0x87c | | 54-mic-capture |
| 5 | RX flush: 0x04 = 1, then 0 | | |
| 6 | 0x84 = 8, 0x88, 8, each read back; repeat the sequence once if a step fails | 0x84 == 8 | 56-mic-gain |
| 7 | Page 1, then 0x79 = 0x00a0, then 0x73 = 0x0c78. Each gets up to 2 tries, with the page reselected | read 0x79, 0x73, 0x83; page 0, 0x86 == 0x8c00 | 54-mic-capture |
| 8 | Common analog stop (e) | | |
| 9 | PMU off: select 0x20a; drain; 0x29 = 0x0014; drain; 0x2a = 0x0000; wait 16. Two tries | read 0x29 and 0x2a twice each: 0x0014 and 0x0000 | 53-mic-supply |

### (e) Restore before returning to the loader

| # | Action | Check | T1 |
|---|---|---|---|
| 1 | Page 1: p1 0x82 low 15 bits must read 0x00c1 | | 29-ispi-full |
| 2 | Stop writes, each with its page selected: p0 0x66 = 0x0094 (16); p0 0x65 = 0x0009; p0 0x66 = 0x0094; p0 0x86 = 0x8c00; p1 0x82 = BIT15 \| 0x0001 (16); p1 0x82 = BIT15 \| 0x0000 (16); p0 0x68 = 0x1900. BIT15 is bit 15 of the read in step 1. Each step gets one retry. Writes are skipped for start steps that were never reached | read back; the digital path must be quiet after each | 29-ispi-full |
| 3 | Page 1: p1 0x82 low 15 bits == 0; p1 0x66 equal to the value read before start | | |
| 4 | Wait 160, then p1 0x82 == BASE82 ^ 0x8000 (bit 15 flips on every full cycle) | | 28-ispi-masks, 29-ispi-full |
| 5 | Page 0: the eight loader words (0x62, 0x65, 0x66, 0x68, 0x69, 0x86, 0x88, 0x89), p0 0x82 == 0, and the digital path quiet. Up to 2 tries | | |
| 6 | Restore the calibration-derived codec words (§3), then check all of them | | 39-first-burst, 44-dpair |
| 7 | PMU off (d9) | | |
| 8 | Select 0x30a; PHY bus check | CR1 == 0x30a, SR == 3 | |

0x30 = 1 is restored earlier, in (b) step 6.

Never confirmed or not restored:

- PMU 0x29/0x2a stay at 0x0014/0x0000. They do not return to the loader's
  0x016e/0x0164; only a stock restart restores those.
- p1 0x82 bit 15 ends flipped after every odd cycle. Its meaning is unknown.
- 0x18 stays 0x20 after any RX until reboot (hardware.md).
- 0x48 bit 3 pulse, PMU waits and voltages, and click amplitude: never
  measured.

## 6. Safety notes

Checks before opening (the bench refuses to start otherwise):

- Digital baseline: 0x00 = 0, 0x04 = 0, 0x08 = 0x44, 0x14 = 0, 0x18 = 0x10,
  0x30 = 1, 0x3c = 0, 0x40 = 0, 0x48 = 63, 0x80 = 0x87c, 0x84 = 8,
  0x8c = OFF, 0x90/0x94/0x98 = 0, 0xe4 = 0.
- DMA: raw TC and error 0, mask 0xc0, global config 0xff1, channels 0 and 1
  all zero, and 0x40130210 = 0.
- CMU: 0x400000a4 = 0x202 and 0x400000ac = 0x0a418820.
- ISPI controller state (§1) and the PHY bus check.
- All eight page 0 words match the loader, and p0 0x82 = 0.
- The pre-calibration codec words are present (0x160 and 0x188 = 0x22e4800,
  0x180 and 0x184 = 0).
- PMU 0x29/0x2a read 0x016e/0x0164 twice.
- The mic analog baseline (c3) holds.
- A GPIO precondition specific to the bench.

During the run:

- 0x86 must read 0x8c00 before every start write and before the gate opens.
- Each start write requires a quiet digital path.
- The gate opens only on verified digital silence.
- The bench requires exact zeros in the first and last 24000 input frames
  of a phrase and |sample| ≤ 8192 in between. Any violation closes the gate.
  This is a bench policy.

| Note | Tag |
|---|---|
| Clicks: toggling the gate bit makes an audible click pair. They disappear when DRE_EN (bit 0 of 0xd0 and 0xd8) is set before opening and cleared after closing. A full power cycle with the gate kept closed gave no audible click. Open on silence, close on silence. Stock closes the gate after about 0.8 s of digital zeros (samples within ±2 at 24 bits) and opens it on the first non-zero sample, with DRE_EN set; Koza does the same at 0.8 s | T1 (41-meter, 44-dpair, 74-clock-switch) |
| Close in this order: gate, then gain, then digital and DMA, then mic, then analog power, then PMU. Shutdown runs even when the digital phase fails. Stop writes always run for every start step that was attempted | T1 |
| Never write 0x86 as a copied whole word from another state. Several stock paths share it, so change only bit 4 starting from the read 0x8c00 (15-output) | stock |
| Never force bit 15 of p1 0x82. The bench never writes a value whose bit 15 differs from the latest read, and it never writes 0x0000 to reset it (21-ispi-page, 24-ispi-retention) | T1 |
| Cleanup mirrors what was attempted. Stop steps 1–4 (0x66, 0x65, 0x66, 0x86) run only if start step 3 was attempted. The p1 0x82 write with bit 0 set (stop step 5) runs only if start step 6 was attempted. Stop step 6 runs only if start step 2 was attempted. The 0x68 restore runs whenever any start write was attempted | T1 |
| Do not copy whole words from the stock model to the board. The values above are the ones checked on T1 (43-stock-usb-gate) | stock |
| Do not run stock self-calibration. With an invalid calibration record, keep the output off. Never write flash | stock |
| Writing 0x00 = 5 (selecting RX) changes the empty FIFO reading to 0x20 until reboot. Every later check must accept 0x20 | T1 |
| The trio digital gain is 0xfffef (−59.5 dB stock step). 0xfffbc (+12 dB) was heard as normal. Louder gains have not been tried | T1 |

## 7. SDK facts not yet exercised on T1 (2026-12-18)

Read from the BES3001 SDK (`platform/hal/best3001`, `platform/drivers/ana/best3001`,
`scripts/link`); the SDK has no board target for this chip. Nothing in this
section has been tried on T1 unless a row says so. Public sources:
the Bestechnic BES3001-SP brief datasheet (Cortex-M4F, 128 KB SRAM, boot ROM,
integrated serial flash, UART and USB download, "hardware DSP").

| Fact | Tag |
|---|---|
| SRAM on BEST3005: 160 KB at 0x20000000 in five 32 KB banks (0x20000000, 0x20008000, 0x20010000, 0x20018000, 0x20020000), code alias at 0x00200000. Plain BES3001 has 128 KB. Koza's layout is in platform/bes3005/memory_map.h; which parts the resident loader owns is still unknown | SDK |
| ROM 128 KB at 0; flash on BEST3005 cached at 0x3c000000, uncached 0x38000000, execute alias 0x0c000000 (the calibration record read at 0x3c07d000 agrees) | SDK; flash base T1 |
| Flash image header: 16 bytes at the flash start, magic 0xBE57EC1C written by the programmer, then the boot code. The SDK puts its factory section (magic 0xBA80, version 1–2) in the last 4 KB of flash; the T1 record at 0x7d000 (header 0x0020ba80, version 3) matches no SDK layout | SDK |
| Clocks: one PLL (PLLUSB) on the USB PHY, 24 MHz crystal. The codec runs from 24 MHz in every SDK rate row; 44.1 and 48 kHz differ only in the resampler steps 0xe8/0xec. CMU at 0x40000000: SYS_CLK_ENABLE 0x60, CODEC_CLK 0xa4 (resampler and IIR clock dividers and sources), SYS_DIV 0xa8 (bits 7:6 select the USB clock: full speed from OSC×2, high speed from PLL 60 MHz) | SDK |
| Sample width: the DAC and the ADC are 20-bit. DAC_MODE 0x30: bit 2 16-bit (halfword DMA, [15:0]), bit 3 24-bit (word DMA, [23:4] used), bit 4 32-bit, bit 5 USB 24-bit packing; the SDK comment says "dac is 20bit". ADC_MODE 0x2c: bits 0–1 16-bit per channel, bit 2 24-bit ([23:4] valid, sign-extended), bit 3 32-bit ([31:12] valid). So 24 or 32 bits from USB carry at most 4 bits more than 16 | SDK; Koza uses 16-bit TX and reads 20-bit RX on T1 |
| Rates: the SDK rate tables give the DAC and the ADC 8 kHz to 384 kHz, all from the 24 MHz codec clock with the same resampler step per family (0x4189374c for 48 kHz multiples, 0x3c361134 for 44.1 kHz). Higher rates are not converted down: the DAC drops its own interpolation (`osr_sel` 0x8c bits 17–18: up4 at ≤48 kHz, up2 at 96 kHz, bypass at 192/384 kHz; `bypass_cnt` skips further stages, marked "low-latency"), the ADC skips decimation stages (`bypass_cnt` 1–3). Only 44.1 and 48 kHz have run on T1 | SDK |
| Codec hardware IIR: IIR_CFG 0xe0 (DAC IIR enable bit 0, per-channel bypass and stage counts, ADC IIR from bit 11, two swappable coefficient banks). DAC_CFG 0x8c bits 28/29 route DAC L/R through it. Up to 8 biquads per the SDK header; the coefficient memory address is not in the SDK, and the SDK never programs it. A FIR engine sits at 0xf0–0x114 with the same gap | SDK |
| 0x80 bit 9 `SIDETONE_IIR_EN` ("sidetone for IIR EQ"), never set by the SDK | SDK |
| DAC DRE: 0xd0/0xd8 CFG0 (bit 0 enable, step mode, threshold offset, initial analog gain bits 7–10: 0 = 0 dB, 0xf ≈ −11 dB, delay, gain offset), 0xd4/0xdc CFG1 (amplitude high, window). ADC DRE at 0xc0–0xcc; gain-step tables at 0x120–0x17c | SDK |
| DAC DC offset: 0x9c (L bits 0–14, R bits 15–29), latched with 0x98 bits 3/4. The SDK's per-unit values come from eFuse pages 9/10 through the PMU | SDK |
| Analog page 0 meanings: 0x62 PGA channel select, LPF VCM, RX config; 0x65 output PA enables with a direct-register bit each (LPPA 0/1, S1PA 2/3, S2PA 4/5, S3PA 6/7, DAC LDO 8/9, VTOI 10/11, tree 14); 0x66 PGA reset and gains; 0x68 earpiece bias, PA gain bits 4–5, over-current bit 9, soft start bits 10–15; 0x69 output select, TX LDO and VCM buffer voltages. 0x86, 0x88, 0x89 and page 1 0x79, 0x82, 0x83 are not in the SDK; page 1 0x73 is a read-only DCO debug word there | SDK |
| The T1 start value 0x65 = 0x00f9 sets LPPA, S2PA and S3PA with their direct bits and only the direct bit of S1PA. The SDK's anti-pop order is different: LPPA, DAC LDO and VTOI first, then S1PA after 1 ms, S2PA after 2 ms, S3PA never; off in reverse | SDK; T1 value |
| USB: DWC2 at 0x40180000, USB interface block at 0x401c0000. High speed needs PLL 60 MHz, the USB LDO and PHY writes on ISPI CS2; the SDK's USB audio is a prebuilt library without a feedback endpoint, matching rate on the device by tuning the codec resampler | SDK |

## 8. Codec IIR coefficient memory (T1, 2026-12-19)

Found with the diagnostic image `headset_peek_dry` (HID report 4 reads and
writes codec words, `tools/koza_peek.py`; both in the tag `lab-images-2026-12-22`), gate closed. Lead: the SDK's
prebuilt BES2300P IIR loader writes Q27 words to codec +0x2000 in 0xa0
blocks; this chip has no loader in the SDK.

| Fact | Tag |
|---|---|
| Codec +0x2000 and +0x2200 are two RAM banks of 80 words (+0x000–0x13c of each 0x200 block), repeated every 0x400 to +0x2fff; the other words in the window are not memory. After the stock firmware and the loader, +0x2000 and +0x20a0 held the same four biquads and garbage after them: the stock DAC equalizer, both channels | T1 |
| Codec +0x3000 and +0x3200 are two more such banks (repeated to +0x3fff). ADC channel 0's IIR (IIR_A) reads its stages from +0x3000: with the route on, zeroing word +0x10 gave exact digital silence for exactly as long as it stayed zero | T1 |
| Stage layout: five Q27 words (1.0 = 0x08000000) in the order −a1, −a2, b1, b2, b0, coefficients normalized by a0; 40 words (8 stages) per channel, channel 1 at +0xa0. The order comes from the stock DAC stages (b1 = a1 in each peaking stage, b0 + b2 ≈ 1 + a2) and was confirmed on the ADC: a 50 Hz notch (Q 5, designed for 48 kHz) lowered the 50 Hz line in the capture by about 14 dB and left 100 Hz, 150 Hz and 1 kHz unchanged | T1 |
| Routing: IIR_CFG 0xe0 = 0x8800 (IIR_A enable bit 11, channel 0 one stage, bits 15–18) and ADC0_CFG 0x84 bit 30 send the microphone through the stage. With garbage coefficients in +0x3000 the capture went to full scale within about a second (the engine's howl guard then ended the session, fault 68); with all channels bypassed (0xe0 = 0x7800) the route passed audio unchanged for a whole 5-minute session | T1 |
| Not useful: the swap bit 28 did not change the read-back status bit 30; switching the IIR clock source in CMU 0xa4 to OSC×2 (0x222) on the fly hung the bus until the bench guard reset T1; 0x48 bit 7 (SDK: IIR soft reset) does not stick. The IIR worked with the loader's 0xa4 = 0x202 and 0x48 = 0x3f | T1 |
| The DAC IIR (IIR_D) reads its stages from +0x2000 (channel 1 at +0x20a0), same layout. Table test with a 1 kHz tone from the earbud into the microphone: IIR_CFG = 0x89 (D enable, one stage per channel) and DAC_CFG 0x8c bits 28–29 with b0 = 0.5 lowered the tone by 5.6 dB; b0 = 0 removed it down to the room floor; the same changes in +0x2200 did nothing. Whether L and R each use their own block was not separated | T1 |
| The firmware's hum filter (core/mic_filter.c, four stages) runs this way from the start of every session; with it on, the capture's 50, 100 and 150 Hz lines were 21, 15 and 13 dB lower than with it off, over three on/off pairs (device 43) | T1 |
| IIR_CFG keeps channel counts for IIR_A channels 0 and 1 only (bits 15–22); a count written to bits 23–26 reads back as 0, so this chip seems to have two ADC IIR channels | T1 |
| IIR_A runs all eight stages of channel 0 whatever the count in IIR_CFG: with the count at 4 and stages 4–6 pass-through, an unstable stage 7 (−a1 ≈ 2, −a2 ≈ 1) sent the capture to full scale within a second; pass-through in stages 4–7 removed it. The stage memory keeps its contents across chip resets and holds random words after power-up, so every unused stage must be written as pass-through (b0 = 1.0, the rest 0). This was the "saturation after a power cycle" of 2026-12-19. The IIR clock source (CMU 0xa4 0x202 or the crystal, 0x232, set with the IIR module in reset) made no difference | T1 |
| The codec sidetone takes the microphone before IIR_A: with 50 and 150 Hz notches on IIR_A the capture lost the 50 Hz line (about 12 dB), but in the ear the hum in the transparency did not change, with or without 0x80 bit 9 (SDK: SIDETONE_IIR_EN). Notches on IIR_D did not change it either, and with bit 9 set and zero gain in both IIR_A channels the transparency stayed. No known filter reaches the sidetone | T1 + listening |

## 9. Microphone gain search (T1, 2026-12-19)

The `headset_peek` images read analog registers of both pages and write the
words below while streaming (HID report 4, address 0x50000000 | page << 10 |
reg << 2). Silent sessions, levels from the capture, a 2 s digital silence
(IIR_A, b0 = 0) as the time mark.

| Fact | Tag |
|---|---|
| p0 0x61 = 0x8000, 0x62 = 0x10ea, 0x66 = 0x0194, 0x67 = 0x1000 while streaming. SDK names: 0x66 bits 8–10 PGA1A_GAIN (here 1; the SDK sets 4 or 5), 0x67 bits 0–2 PGA2A_GAIN (here 0) | T1, SDK |
| Writing PGA1A_GAIN 1–7 and PGA2A_GAIN 0, 2, 4 changed neither the room level nor the 50 Hz line in the capture; the words read back as written. On this chip these fields do not set the microphone gain | T1 |
| Clearing p1 0x73 bit 0 (mic analog on) while streaming sends the capture to full scale within a second (engine fault 68) | T1 |
| Toggling each other bit of p1 0x79 (except bit 11) and p1 0x73 for 3 s: no change repeated over four rounds beyond the room's own variation (about ±2–6 dB per band) | T1 |
| The 50 Hz line in the capture is about −70 dBFS and moves by up to 20 dB with the listener's hand near the earbud or cable; the transparency does not change it. Electrical pickup, not sound | T1 |

## 10. Standalone boot: flash layout, boot mode and recovery (2026-12-19)

What Koza needs to run from flash without the fixture. Flash layout and slot
selection were found on the bench while patching the stock volume
(usbval README, 2026-12-14); the rest is from the SDK and not yet exercised.

| Fact | Origin |
|---|---|
| Flash (512 KiB, cached at 0x3c000000, execute alias 0x0c000000): 0x00000 update loader (`bes3001sp_ota`); 0x04000 loader data; 0x06000 firmware A; 0x2e000 firmware B; 0x7d000 codec calibration; 0x7e000/0x7f000 factory data (empty on this T1) | T1 (bench) |
| The update loader picks the firmware by the word at 0x4004, then 0x5004: `AAAA` boots A, `BBBB` boots B, anything else A. It checks only the magic 0xBE57EC1C at the start of the chosen firmware: no CRC, no signature. Without the magic in A it boots B. Writing `BBBB` to 0x5004 and clearing 0x4004 switched this T1 to B; clearing 0x5004 switched back | T1 (bench, used to patch slot A) |
| Writing flash: the chip's download loader (USB `be57:0101`, CDC) accepts WRITE (0x02) when boot mode bits 4–5 (READ/WRITE enabled, value 0x30 at 0x40000050) are set, and reaches the flash controller at 0x40140000 | T1 (bench) |
| Flash controller words (v2 controller, which the SDK selects for BEST3005; base 0x40140000): 0x00 command (bits 0–7) and address (bits 8–31); 0x04 mode: bit 0 new command (a command with a TX block or RX), bits 12–24 block size, bit 25 continuous read; 0x08 TX FIFO (byte writes); 0x0c status: bit 0 busy, bits 4–7 RX count, bits 8–12 TX free count; 0x10 RX FIFO; 0x14 timing: bits 16–23 clock divider, bit 6 quad command, bits 4–5 quad and dual data; 0x18 FIFO clear: bit 1 TX, bit 0 RX | SDK; 0x00–0x18 used by the bench's writer on T1 |
| Commands as the bench's writer sends them on T1: a plain command is `mode &= ~1` then `command = code \| address << 8`, then wait for not busy. Status (0x05): clear both FIFOs (0x18 = 3), `mode = (mode & ~0x1fff000) \| 1`, `command = 0x05 \| 0x100 \| 1 << 13`, wait for RX count 1, read 0x10, then `mode &= ~1`. Program: write enable (0x06), status must read 0x02, clear the TX FIFO, `mode = (mode & ~0x1fff001) \| 16 << 12`, 16 data bytes into 0x08 (the TX free count then reads 0: the FIFO holds 16 bytes), `command = 0x02 \| address << 8`, poll the status until bit 0 clears. Sector erase: write enable, `command = 0x20 \| address << 8`, poll. Read back through the uncached alias 0x38000000 | T1 (bench) |
| 0x7c000–0x7cfff is erased in the factory flash copy and outside both firmware slots: Koza keeps its settings there ([firmware.md](firmware.md)) | factory copy |
| Image header: 16 bytes at the image start, the SDK's non-secure `boot_hdr`: magic 0xBE57EC1C, security (u16) 0, version (u16) 0, reserved 0, build-info pointer. The entry follows at +0x10 and runs through the execute alias 0x0c000000. Read on T1 2026-12-19: slot A `1c ec 57 be`, three zero words up to the pointer 0x3c028dc0; slot B the same with 0x3c050dc0 (the same offset from its slot); both start the same reset code at +0x10, which first loads its own MSP. The update loader at flash 0 has the same layout and the ROM enters it at 0x0c000010 (bench notes). The SDK's 32-byte `boot_struct_t` with four more reserved words is the secure and programmer variant, not used here | T1, SDK (`utils/boot_struct`) |
| Boot mode register: CMU 0x50 (0x40000050). Software bits: 4 READ enabled, 5 WRITE enabled, 7 FORCE_USB_DLD (enter the USB download loader), 10 SKIP_FLASH_BOOT, 16 REBOOT, 25 REBOOT_FROM_CRASH, 29–31 for the application. The low hardware bits give the reset cause: bit 0 watchdog, 1 global, 2 RTC, 3 charger | SDK (`hal_bootmode`) |
| On BEST3005 a write lands two bits higher than it reads: to set read bits `b`, write `((value \| b) & ~0xf) >> 2`; to clear, `((value & ~b) & ~0xf) >> 2`. In the download loader the register reads 0x32 | T1 |
| Setting bit 7 this way and then a global reset brings up the download loader (`be57:0101`) instead of the flash firmware; with no host it returns to the flash firmware after about 5.4 s | T1 |
| The watchdog with LOAD 16000 and CONTROL 3 resets the chip about 2.0 s later (two periods, so about 16 kHz). Bit 7 survives that reset: the chip comes back in the download loader | T1 |
| Bit 31 survives a watchdog reset, a full boot of the stock firmware and its `FW_UPDATE` reboot: read back as set after setting it, as clear after clearing it. Neither the ROM, the update loader nor the stock firmware touches it, so it can carry "Koza did not reach a healthy state" across a reset. Left clear on T1 | T1 |
| Global reset: CMU PRESET_SET 0x3c, bit 15 (`HAL_CMU_MOD_P_GLOBAL` = 29, P group from 14) | SDK; works on T1 |
| Watchdog: 0x40002000, ARM SP805 layout: LOAD 0x00, VALUE 0x04, CONTROL 0x08 (bit 0 interrupt, bit 1 reset), INTCLR 0x0c, LOCK 0xc00 (unlock 0x1ACCE551) | SDK; reset works on T1 |
| Download loader messages: 0xBE, type, sequence, length, payload, checksum = 0xFF − (sum of the preceding bytes & 0xFF). After the loader's greeting the host sends SYNC (0x50) with payload 0x01; the loader confirms with SYNC whose first payload byte is 0x02 | public bestool notes (github.com/Ralim/bestool, MIT); T1 (bench) |
| Transport of `be57:0101`: CDC, data on bulk OUT 0x02 and IN 0x82, 64-byte packets; the bench detaches the kernel driver from interfaces 0 and 1, sets line coding 921600 8N1 and DTR/RTS | T1 (bench) |
| Code into RAM: CODE_INFO (0x53) with {address, length, CRC-32 (zlib) of the bytes}, answer 0x53 with payload 0x00; then an 8-byte CODE frame `BE 54 00 03 00 00 00 cs` followed at once by the raw bytes, stored at the address, answer 0x54 with payload 0x20; RUN (0x55, no payload) reads {entry, parameter, stack} from the address and, with stack 0, calls entry(parameter) on the loader's stack. Accepted range 0x200018d0–0x20027000. The loader's interrupts stay enabled for the code it calls | T1 (bench) |
| After a Koza session the microphone supply stays off (PMU 0x29 = 0x0014, 0x2a = 0x0000) through a global reset; a Koza start right after one (a restart after a flash update, or the download loader entered from Koza) reads that pair, not 0x016e/0x0164. `t1_analog_begin` accepts both | T1, 2026-12-22 |
| The stock firmware enters the download loader on two vendor requests: control OUT (bmRequestType 0x40, bRequest 0) with the ASCII text `FW_UPDATE`, answered by control IN (0xc0, 0) with `1`; then `SYS_REBOOT` the same way, which resets before it answers | T1 (bench) |
| Open: what the ROM and the update loader leave set up (clocks, USB PHY, pads) when they jump to a firmware; whether the ROM offers USB download at every power-up without the boot mode bit; how the loader computes the entry address (the SDK convention is image start + 0x20) | open |
