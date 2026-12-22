# Stage 1 · Cortex-M4 bring-up

Interface baseline: bes3005-spec v0.11.1. The build has no dependency on the specification checkout. The model implements SIM-01 and SIM-02. CPU-01 is a family reference only.

## Reproduction

Run `./tools/check.sh` and inspect `build/arm/Testing/Temporary/LastTest.log`. The ELF contains the initial stack pointer, reset entry, 14 further core exception slots, BSS initialization and a SysTick handler. Other core faults stop with 0xBAD00001. External device IRQs are not modeled. The simulator sets the vector base. Its ELF loader initializes data in place.

| Virtual resource | Contract |
|---|---|
| Code | 16 KiB at 0x20004000. The callable probe occupies a fixed section at 0x20006000. The linker checks overlaps and a 256-byte probe budget |
| Data | 14 KiB at 0x20008000. The mailbox comes first, followed by static data |
| Stack | 2 KiB ending at 0x2000C000. The link check reserves space but cannot measure runtime high-water marks |
| Timer | SysTick reload 23999 at an assumed 24 MHz, one interrupt per millisecond |
| GPIO | Renode DesignWare fixture at 0x40001000. Active-low EQ input on line 4 (GPIO-03). Active-high RGB outputs on 3/2/1 (GPIO-05) |

The first four mailbox words hold the KOZA marker, elapsed milliseconds, accepted presses and missed sample periods. The next eight pairs hold timestamp and RGB code. Read only the last eight valid pairs by press index modulo eight while paused. The foreground owns the trace. This is a minimal event history, not a crash recorder.

The test injects a 10 ms pulse followed by three 40 ms presses with 30 ms releases. Expected observations are zero events after the pulse, blue/green/red in order, three total presses and no missed samples. The input bit must be high after release and low during each color read. On 2026-12-16 Renode 1.17.1 produced 230 ticks over 230 ms and the first accepted event at 71 ms. These numbers describe simulated time only.

## Returning probe and hardware boundary

The separate `probe.bin` contains a single Thumb C function, embedded byte-for-byte into the simulator image. It checks eight local words and returns the seed XOR 0x4B4F5A41. A seed of 0x12345678 must return 0x597B0C39 before the application can proceed. The local GCC 16.2 build produced 80 bytes with 40 bytes of static stack use. Recheck size, disassembly and stack usage for each compiler. The probe exercises only its own stack, never the full SRAM.

### Physical KZ T1 result · 2026-12-16

**PASS for the returning function** from commit `5d722c8`. The 80 transmitted code bytes matched both the standalone binary and the section extracted from the Renode ELF. SHA-256 was `1f24effe29f21600efc2f02c29d847cfc2cb9682410006ce4a9959bce0b6525d`.

| Observation | Result |
|---|---|
| Before test | KZ Acoustics T1, USB be57:0238, high speed, playback and capture closed |
| Execution | The resident loader called the function in RAM at 0x20006000 with its own stack. The same function runs under the virtual reset harness in Renode |
| Checkpoint | Input 0x12345678 returned 0x597B0C39 in both environments. The recorded transfer CRC and response checksum verified independently |
| After return | The loader acknowledged the result and remained enumerated as be57:0101 CDC at 12 Mbit/s. Returning to audio mode requires a power cycle |

The test issued no flash commands. It validates this stack-local exercise on one unit. Available stack headroom and alignment were not measured independently. The full koza.elf still assumes virtual reset, simulated clocks and virtual pads. Keep it off physical devices. Real SRAM extent, audio-mode clocks, interrupt ownership and electrical pin configuration remain open.

### Loader measurements · 2026-12-16

See bes3005-spec v0.6.0, CPU-02, TIMER-01, GPIO-01 and USB-02. The resident loader used a downcounter at approximately 15,985 Hz over 6.086 seconds. This is TIMER0, not the core clock. The DWT probe returned zero and gave no reliable CPU frequency. A subsequent RAM test (CPU-03) measured 5,124,675 processor-clock SysTick cycles over 1,024 TIMER0 ticks. Calibrating TIMER0 at 15,985.11 Hz gives approximately **80 MHz in the resident loader**. This test did not enable a SysTick interrupt. The virtual 24 MHz setting remains synthetic until the clock configuration for the standalone application is known.

The current vector base was 0x20000000. IRQ 4, 7 and 13 were enabled in the NVIC. No vector was replaced and no physical interrupt handling by Koza was tested. The GPIO input stayed at 0x1C0 in two sessions of 120 samples each, before conditioning the input (see GPIO-03 below).

The DWC2 hardware fields indicate internal DMA, 968 FIFO words and six endpoint numbers beyond EP0. Budget four additional IN endpoints per the TinyUSB 0.21.0 field interpretation. Confirm enumeration and traffic separately.

### Automatic return to audio · 2026-12-16

**PASS, three consecutive cycles** on one headset via the external USB hub (bes3005-spec v0.6.0, CALL-02). A separate lab fixture ran the same 80-byte probe, restored the loader interrupt context, received 0x597B0C39 and requested a normal loader reboot. Each cycle returned to be57:0238 at 480 Mbit/s with playback and capture registered in ALSA. No cable, port power, or flash changes were required. The experiment verifies enumeration only. It does not demonstrate recovery after a hang, and the simulator ELF remains unsuitable for hardware.

### Button input · GPIO-02

The hardware fixture observed line 4 high with a pull-up enabled during both a short control and a 12-second sample. The original loader configuration returned low. No synchronized physical press was established. Both runs verified restoration and automatic return to audio.

### Held and released EQ key · GPIO-03

On 2026-12-16, the same pull-up configuration gave 250/250 low samples with EQ held and 250/250 high samples after release on one T1. Both sessions restored the loader state and returned to audio. The Renode fixture now models active-low GPIO4 and the board layer converts the electrical level into a logical press. The regression test failed with the old polarity and passed after correction. These separate sampling windows do not measure bounce or physical GPIO interrupts.

## GPIO output test on KZ T1 · 2026-12-16

A separate RAM test drove GPIO1, GPIO2 and GPIO3 high individually in two rounds on one headset. All six masked input samples matched the selected output (bes3005-spec GPIO-04). The host verified restored register state and USB Audio enumeration with playback and capture registered. This checks the loader environment only. On a repeat run the observer saw blue, green and red in order, matching the Renode model (GPIO-05). The combined hardware test below uses these assignments.

## Interactive RAM call on one T1 · 2026-12-16

Build with `./tools/check.sh`. The separate `build/arm/interactive.bin` is a returning Thumb function at 0x20006000 for an external lab fixture. It requires a caller-provided stack, exclusive GPIO access, the GPIO-06 loader profile, a running TIMER0 and caller-managed interrupt context. The 1 KiB link limit is a build budget. It does not establish available RAM. CI builds the image and tests pad transitions on host arrays. Renode exercises the shared GPIO operations and button filter in the simulator application. Neither CI target connects to a headset.

The board starts blue. Each accepted press advances to green, red, then blue again. The call polls every 16 TIMER0 ticks, filters for 20 sample intervals and checks the previous LED mask on every sample. A key already held at entry can count as a press. After 15,000 samples the call restores the loader profile. A skipped sample, mismatched input or exhausted loop budget also triggers cleanup. A stalled CPU still requires external recovery.

The 484-byte image returned 0xA0000054 after 15.015 s. Bits 27–4 count five presses, matching the operator count. Bits 3–0 report red (4). All scheduled LED readbacks passed. The operator did not separately verify a sustained hold. A host regression checks three seconds of continuous assertion and a new press after release. The fixture verified GPIO, pad and interrupt state before reboot. Both ALSA endpoints returned at USB high speed. No audio stream or physical GPIO interrupt was tested.

## Returning SysTick test · 2026-12-16

The `irq_window` test runs an 80 MHz Renode model. The simulated caller embeds the 2,560 bytes of `irq.bin` verbatim. The build checks byte equality. The test verifies temporary VTOR at 310 ms, a completed 320-tick call at 330 ms, restoration of MSP, VTOR and SysTick, and refusal when PRIMASK is set. The simulated TIMER0 address is a passive memory cell. Only the hardware provides a timing reference for this experiment.

The fixture supplies a valid saved vector table in R0, sized for the reported NVIC. The call requires privileged thread mode using MSP, no interrupt masks, no enabled external interrupts and an idle SysTick. It reserves a separate stack and copies the supplied vectors to 0x20006400, replacing only SysTick. The handler increments a counter. Foreground code samples TIMER0, stops SysTick and restores the entry context before returning. The call returns 0x4B5A0140 on success. Codes 1–6 indicate an incompatible caller, busy peripherals or invalid table, failed VTOR switch, incomplete sample window, failed restoration or guard damage respectively. A pointer alignment check cannot prove the caller supplied readable memory.

On one KZ T1 the 320-interrupt image returned 0x4B5A0140 three times. Its SHA256 was `520841f9ee79273da90582df09d27b347a23de40ce79973d1a4ecad1693de754`. Each call restored VTOR to zero. The external fixture then restored the USB loader context (CALL-03) and verified audio enumeration after reboot.

Two earlier 64-interrupt calls exceeded the timing tolerance. IRQ-01 records all five measurements. With a fixed reload of 79,999, the last 256 periods spanned 4,138, 4,111 and 4,092 TIMER0 ticks across the three longer calls. Treat the startup clock as approximate. These tests establish exception delivery. They do not validate external GPIO interrupts, unattended recovery, a sleep state or an audio clock.

## Idle race in the simulator

The foreground can read an unchanged counter, take a SysTick exception and then execute WFI after the exception has returned. The old loop lost that wake-up and waited for the following tick. The `wait_race` regression forces this interleaving. It observed ticks 1, 2, 3 before correction. The new foreground wait masks exception entry briefly, checks time again and executes WFI only while the sample is current. It then enables interrupts. This function requires an unmasked foreground caller. The test observes 1, 1, 2 in Renode. Physical sleep and wake sources remain untested.

## GPIO4 interrupt delivery · 2026-12-16

The separate EQ targets use the returning SysTick fixture and temporary IRQ9 vector (GPIO-07 and IRQ-02). The handler checks GPIO4, acknowledges the edge and increments a bounded counter. An unexpected source or more than 256 events disables the line. The foreground checks a candidate press and release with the existing debounce filter. The CPU still polls the timer. This test does not enter sleep.

- `eq.bin` observes falling edges for 12,000 ticks. Renode supplied a 5 ms pulse, a 700 ms hold and a 60 ms press. Three edges yielded two accepted presses. The physical window produced zero events without a confirmed button press.
- `eq_self.bin` temporarily changes the input mux and pull-up without driving the pin. The simulator models pad registers as storage and receives button events independently. The hardware exercised actual pad transitions. Three physical runs each returned 0xA0003003, indicating three IRQs and three accepted events. The low sample counts varied from 486 to 506. Only this diagnostic also samples the input unconditionally.

Both run from the 2,560-byte call area. The build checks each embedded image against its binary. The linker reserves a fixed report at 0x200063F0. ARM GCC 16.2.0 emitted 968 bytes of self-test code before workspace and alignment, leaving little space for compiler variation. The self-test uses link-time optimization. The hardware results cover the tested images only. The fixture verified restoration and USB Audio registration after every run.

### Manual EQ repeat · 2026-12-16 10:06

The operator confirmed completing the requested sequence of two short presses and one hold. In 11.938 seconds the physical T1 returned 0xA0004003, four IRQ9 events and three accepted presses. This matches the requested count. Aggregate counters cannot establish the cause of the extra edge or the precise hold duration. Register checks passed and both ALSA endpoints returned at 480 Mbit/s. The following WFI test uses a separate image.

## WFI wake source · 2026-12-16

Two additional returning calls use a nominal 100 ms SysTick period. Both reject deep sleep and sleep on exception return. A valid early wake requires a newly pending IRQ9 across WFI, no pending SysTick, a downcounter decrease of more than 80,000 cycles and an increase in the acknowledged event count. The test masks exception entry during the snapshots and immediately restores it. The first qualifying edge ends the test. This diagnostic does not debounce presses.

- `wake.bin` returns 0xB0000001 for a qualifying edge or 0xB0000000 after 120 timer ticks. The first two hardware windows reached the timer deadline. A physical button press in the second window remains unconfirmed.
- `wake_self.bin` releases the pull-up and restores the original GPIO4 mux after two timer ticks. On the T1, all three attempts returned early with one IRQ9 before the next tick (bes3005-spec IRQ-03). At nominal 80 MHz the three measured waits were 54.5, 53.6 and 47.9 ms. These include the time for the input to change. No current or wake latency measurement was made.

The report words at 0x200063F0 are the pre/post SysTick values, nominal elapsed timer milliseconds in whole periods and IRQ9 count. Renode supplies the edge independently at 250 ms because its mux storage has no electrical behavior. The timeout case supplies no edge. The periodic timer provides a return path only while its clock runs. An independent recovery mechanism is still needed before testing deeper sleep.

### Manual EQ wake · 2026-12-16 10:27

With the operator pressing EQ, wake.bin returned 0xB0000001 and one IRQ9 after three full timer periods (IRQ-04). The last WFI interval spanned 3,322,505 cycles, ending before the next SysTick. Register checks passed and USB Audio returned at 480 Mbit/s with playback and capture registered. Power consumption and wake latency remain unmeasured.

## Boot primitives for a flash switch — 2026-12-19

A 116-byte position-independent payload run from the download loader's RAM
(code with sp = 0 at 0x20020000), one run per loader session because a
second run in the same session timed out. Results were read from where the
chip went after its reset (USB product id), so no session had to return.

| Payload | Result |
|---|---|
| boot mode bit 7 by the SDK's BEST3005 formula, global reset | download loader (`0101`), back to stock after 5.4 s |
| watchdog LOAD 16000, CONTROL 3 | reset about 2.0 s after RUN, stock |
| bit 7, then watchdog | reset at 2.0 s, download loader |
| bit 31 cleared, watchdog, stock boot, then "bit 31 set? → bit 7 + reset" | stock: bit clear |
| bit 31 set, watchdog, stock boot, same check | download loader: bit kept |

A replug in between showed no download loader at power-up, confirming the
bench's eFuse reading that USB download needs a live firmware. Payload and
logs: bench `boot_probe/`.

## Standalone build from RAM — 2026-12-19

`headset_standalone_dry` is the standalone build with a 20 s session that arms
the watchdog (about 4 s) and boot mode bit 31 itself, as the flash switch would.
On T1, from the bench loader: the session ran its full 21 s with engine 0, so
the watchdog was fed throughout. At the end Koza set bit 31 and reset the chip,
and T1 came back as the stock headset 2.5 s later, with no replug. Not yet
tested: starting from the update loader instead of the bench download loader.

Later the same day the standalone build gained a host check: it feeds the
watchdog past 10 s only once the host has configured the device and the engine
has run cleanly for 3 s. Otherwise the watchdog resets the chip into the stock
firmware. Rerun on T1 from RAM: the full 21 s session ran, and T1 came back as
the stock headset with no replug.

## Hum filter saturates the capture — 2026-12-19

After the boot experiments and a replug, every session that routed the
microphone through IIR_A stopped at about 2.3 s on fault 68 (capture above
half-scale for 1 s). This also happened with the very image (same sha256)
that had run 30 minutes with the filter that morning. With the filter off,
the same sessions ran cleanly. What did not help: copying the four stages into
the second coefficient bank (+0x3200), switching IIR_A off and on, and halving
stage 0's numerator (−6 dB). The cause is open. The filter is now off by
default; `koza_ctl.py hum on` still enables it.

## Switch and Koza in flash — 2026-12-19

With the user's consent, the bench tool `koza_flash.py` (usbval) wrote two
things to flash. The Koza image went to 0x51000, into free flash. The switch
went to 0x2e000, after erasing the first sector of the factory copy in slot B.
The slot markers (both 0) and slot A were not touched, so the update loader
still starts the patched stock firmware. Every write was checked before and
after against the backup. The tool writes 16-byte pages and finished in 24 s.

The update loader does not start the switch yet. For these tests a RAM stub,
run from the download loader, cleared boot mode bit 31 and jumped to
0x0c02e011:

- The first switch ran in place from flash. The first instruction fetches
  were very slow from the download loader, and it took 15 s to hand over. The
  switch now copies itself to 0x20005000 and runs there, and Koza enumerates
  0.8 s after the jump.
- Koza then stopped on fault 68, with audio blocks arriving 5.7 times too
  slowly. The cause was a stale `koza_flash.bin`: CMake did not rebuild it,
  because its rule depended on the target, not on the file. It still held the
  17:54 build, with the hum filter on from the start. The rule now depends on
  the file, and `check-usb.sh` compares the payload with
  `headset_standalone.bin`.
- With the current image: RX every 40 ms, TX 1000 blocks/s, no faults, the
  transparency key level at 2, and still running past the 10 s limit for
  becoming healthy.

The switch now also disables and clears every NVIC interrupt and stops SysTick
before it starts Koza, as the bench guard does. Whatever started the switch
may have left its own handlers enabled.

Open: the switch's jump to stock (0x0c006011). Tried once from the download
loader with bit 31 set, it left T1 on the loader's USB device, and a replug
was needed. The stock firmware may not start from that state. From the update
loader at power-up it is still untested.

## Boot through the switch — 2026-12-20

With the user's consent, `koza_flash.py --boot-b` erased the marker sector
0x5000 (all `FF` in the factory dump; only 0x5004 had been zeroed since) and
wrote `BBBB` at 0x5004. 0x4004 stays 0, so the update loader now starts slot
B, the switch. `--boot-a` undoes this without an erase: it programs 0x5004
back to zeros.

Before that, both of the switch's exits were tested from the download loader.
Bit 31 cleared: Koza ran cleanly. Bit 31 set: stock came up in 0.5 s. A direct
jump to slot A at +0x10 also came up in 0.5 s. The earlier "hang" came from
the old in-place switch, which was still running when the watch ended.

At every start through the update loader (soft reset or power cycle), T1
ends up in the stock firmware. Two RAM trails show why. The switch writes one
at 0x20026f00. Standalone Koza writes one at 0x20026c00: the stage it reached
and, at the end, its report. The stock firmware leaves both alone, and the
bench reads them back from its loader.

1. The switch starts Koza and sets bit 31. In the trail, the key reads up
   (GPIO_IN 0x1d0, 0 of 16 samples low), the header and the CRC pass, and
   PAD_MUX is 0x00ffffff.
2. Koza passes the pad check (level 2), but `port_start` fails (`usb` = 1).
3. Koza sets bit 31 and resets the chip. The switch sees bit 31 set, starts
   stock and clears it.

So the fallback works on real starts. Koza does not yet start cold.

At entry, the CMU differs from the bench loader's state as follows (the
update loader's value first):

- SYS_CLK (+0x60): 0x42 against 0x000c2162. The bench loader has set
  PU_PLLUSB, EN_PLLUSB, EN_CLK_USB48M, SEL_PLL_SYS and RSTN_DIV_SYS.
- I2C_CLK (+0x74): LOCK_PLLUSB (bit 26) set only after the bench loader.
- SYS_DIV (+0xa8): 0x230 against 0x2b1, that is SEL_USB_SRC 0 against 2
  (PLL 48M) and CFG_DIV_SYS 0 against 1.
- USB core: unconfigured after the update loader, as expected.
- The module clock enables (+0x00 to +0x1c) are the same.

After the update loader, the CPU and USB run from the 24 MHz crystal, and the
USB PLL is off. On the bench path, the stock firmware has always run before
Koza and left the PHY, PMU and codec set up. The reset and the download
loader keep that state, and Koza's baseline checks expect it. A cold start
must set up all of it: USB PLL and system clock, the ISPI controller, the USB
PHY (the SDK's full-speed `usbphy_open`: PHY registers 0x01, 0x06 to 0x09 on
chip select 2), the PMU supplies and the codec.

## Cold start from flash — 2026-12-20

Standalone Koza now records a probe at entry (0x20026c00). The probe holds
the ISPI controller registers, then through ISPI the USB PHY (0x00–0x23), the
PMU (0x00–0x3f) and analog pages 0 and 1 (0x61–0x90). It also holds USB core
and CMU words. Three starts were compared:

- **Bench loader** (RAM session): the reference.
- **Soft reset from the bench loader** (the flash tool's reset): CMU and USB
  core are cold, analog is warm. PMU 0x32 and 0x34 differ.
- **Power-up:** everything above differs, plus the ISPI controller
  (CR0 0x180100 against 0x180300, PMU selected, stale RX), PHY 0x01
  (0x58f8 against 0x58f9), and about 35 analog words (page 0 0x62 reads
  0x0002 against 0x10ea).

After the bench loader's PRESET reset, the CMU can stay warm. The flash
tool's reset and a power-up leave the USB PLL off.

The cold start, in order:

1. Clocks: PU_PLLUSB, about 1 ms, EN_PLLUSB, EN_CLK_USB48M. SYS_DIV
   SEL_USB_SRC = 2 and CFG_DIV_SYS = 1, then RSTN_DIV_SYS and SEL_PLL_SYS.
2. ISPI setup to the loader's frame format.
3. PHY 0x01 bit 0. The SDK's full-speed open would also rewrite 0x06, 0x08
   and 0x09 away from the loader's values, so it is not used.
4. PMU 0x32 = 0x3303 and 0x34 = 0x1b80. When page 0 shows a cold codec,
   the loader's page 1 words, then its page 0 words. On a power-up, page 1
   0x6e–0x71 and 0x89 did not read back as written. These are status or
   calibration bits and are no longer written.
5. USB core, when GAHBCFG = 0: two soft resets around the PHY selection
   (GUSBCFG 0x40001440), DCFG full speed with NZLSOHSK, the loader's FIFO
   sizes, GAHBCFG DMA with 16-word bursts. B-valid is forced if not sensed.
   Then the warm handoff as before, without the enumerated-speed check.

Results on T1:

- **Flash tool's reset:** Koza enumerated and ran 67 s with no faults. The
  stock command (`koza_ctl.py stock`, level report 0xee) ended the session,
  and stock came up 2 s later.
- **Power-up by the user:** T1 started as Koza Duplex. All cold steps ran
  (flags 7). It ran 38 s with engine and analog faults 0, no underruns and
  level 2, until the stock command.
- **Warm RAM session afterwards:** unchanged, 20 s clean.

Only digital counters were checked. Nobody has listened to the flash build
yet. RAM 0x20026400–0x20026f1f survives the stock firmware; 0x20018000–
0x200263ff does not.

### Key escape and first listening from flash — 2026-12-20

- **Key held at power-up:** T1 came up as stock. The switch trail reads key
  1, all 16 samples low, attempt 0, header and CRC ok. So the key alone
  chose stock.
- **Power-up without the key, earbuds in the ears:** Koza Duplex, music from
  the host, the user spoke with transparency at +12 dB. After about 3.6
  minutes: engine and analog faults 0, 5394 RX blocks, no underruns or drops,
  196 rate updates, a mean playback queue of 192 frames.
- **Listener:** volume roughly fine. Their own voice was audible, with a
  noticeable delay. No clicks, crackle or dropouts, also at connect.

`koza_ctl.py stock` then returned stock.

## Flash build with 5 ms capture blocks — 2026-12-21

With the owner's consent, `koza_flash.py --write f404f2aa17f4 efce367d62b2`
wrote the current `koza_flash.bin` at 0x51000. The switch, the markers and
slot A were unchanged, and the whole flash compared against the backup.

After a power cycle T1 started as Koza Duplex (full speed). Over 10 s the
live counters showed:

- RX blocks rose 0x65e -> 0xe2e (200 per second, 5 ms blocks);
- TX about 1000 per second;
- engine and analog faults 0, no underruns, no drops.

## Android: no sound until the speaker starts unmuted — 2026-12-21

On the Pixel 7a, Koza from flash (707c37fca723) played nothing (user report).
The speaker feature unit started muted, and only a host's SET_CUR unmuted it.
PipeWire sends one at once; Android keeps its own software volume and did not.
Since 018f059 the headset starts unmuted at 0 dB (the bridge build still starts
muted). The Linux behaviour is unchanged.

With that build in flash (9ea4a32bfd94), the user reported that sound plays on
the Pixel ("works so far"). Subjective only: the phone's volume control,
calls and the microphone on Android are not checked yet.

## Settings in flash, first writes from Koza — 2026-12-21

Before writing (silent `peek_dry`, reads only):

- The flash controller read mode 0x00001000 (no continuous read), timing
  0x02084084 (no quad or dual lines) and status 0x1082 (TX free count 16).
- Sector 0x7c000 was erased in all 1024 words.

With consent, `headset_settings` from RAM. The host set level 1, preset warm
and hum off with `koza_ctl.py`.

- **First image.** The live settings byte went to 0x6: writing was switched
  off. A later read of the sector showed three records written as
  01 00 00 00 00 00 00 00 53 00 00 00 4b 00 00 00. Each 32-bit store to the
  TX FIFO (0x40140008) queued four bytes, so the FIFO filled after four
  "bytes", the program ran, and the read-back failed three times.
- **Fix.** Byte stores (`strb`), as the SDK and the bench use.
- **Fixed image (5-minute session).**
  - After the three changes: settings byte 0xa, one record written and read
    back.
  - After `eq clear`: 0x12, two records.
  - Engine and analog fault 0, 0 underruns, 0 dropped frames.
- **Next session.** It started with the settings byte 0x3 (loaded) and read
  back preset clear, level 1 (+6 dB) and hum off. The three bad records stay
  in slots 0-2 and are skipped.

### Flash build with settings — 2026-12-21

With consent, e971b408ad02 was written to flash. The bench left the settings
sector alone.

On the phone, after a replug (user report): the stored settings came back,
and play/pause and next track work. The user asks for the controls on the
headset's in-line microphone button: the key on the T1 itself is awkward to
use.

## In-line key on the microphone — 2026-12-21

The user says the key on the in-line microphone block shorts the
microphone.

**Recording.** A silent session (`long_dry`) recorded 30 s while the user
pressed the key three times. Each press is the same shape:

- a jump from the noise to +28000…+32767 within two samples, decaying
  with a time constant of about 92 samples (1.9 ms);
- flat (±2) while held;
- a bouncy swing to -25000…-27000 at release.

Handling the block reached at most about 2400.

**Detector.** `core/mic_key.c` found the three presses at the right times
and nothing in the 30-minute PipeWire recording.

**First listening session** (`music`, output open). The user heard a
strong click in the ears at each press, through the codec's sidetone. The
host lost the device four times (220, 239, 265 and 483 s) without the
firmware disconnecting. The cause is not known.

**Cued session** (`music`, transparency off). The firmware counted 9
presses and sent 9 Play/Pause keys; Linux received each one (KEY_PLAYPAUSE,
164) 0.5–1 s after the press (the double-press wait). There were no
disconnects. With a player running, the key paused and resumed it (user
report). In transparency the press click is still unpleasant.

**Click fix** (8d584e3). The loop now reads the active RX block as far as
the RX channel's destination register shows it written, and cuts the
sidetone at the first suspicious rise, before confirmation. In-ear,
`music` session at +6 dB: the click at the press is gone (user report).

**Earlier sidetone cut** (8d584e3). The loop now reads the active RX block
as far as the RX channel's destination has advanced, and cuts the sidetone
at the first rise. With transparency at +6 dB the firmware counted 10
presses, but the user heard the press click "the same" as before. The
sidetone carries the jump to the ears before the decimated sample reaches
RAM, so software cannot hide the press click; the release click (sidetone
off while held) and the clicks in the recording (muted) are hidden. Kept as
a known limit.

With consent, a89734cc8656 (in-line key, settings) was written to flash,
SUCCESS on the third try. The settings sector was left alone. The first try
stopped on a permission error, 3 s after the stock firmware enumerated
(udev not done). The second timed out at the loader's first command:
WirePlumber was stuck in D state opening the stock T1. A replug cleared it.
Nothing was written in either.

## False in-line key presses from loud sound — 2026-12-21

The user reported that loud sounds trigger the key; the stock firmware
turned the volume down on them. A diagnostic build (`headset_keyrec`, the
recording not muted on a press) recorded the microphone with loud sound.
From 38.9 s the microphone clipped at both rails for seconds. The detector
reported 4 presses inside it (one Play/Pause, one Next). Every false jump
had a full-scale sample in the 20 ms before it and no silence in the
100 ms after it. The three real presses had at most 1966 before the jump
and settled below 2700 from 10 ms on.

**Change.** The detector now also requires no sample above 16000 in the
20 ms before the jump, and none above 6000 from 10 to 40 ms after it; the
press counts at 40 ms. A tap shorter than 40 ms is not counted.

**Check on recordings.** The real presses: 3 of 3. The loud recording:
0 presses. 40 earlier bench microphone recordings (about 2 h): 0 presses,
at most one rejected jump each.

**Second finding.** At 50.3 s, after about 1 s of continuous clipping with
the sidetone already off (the howl guard had muted it at 39 s), the engine
stopped with fault 68 and the session ended. Loud sound at the microphone
stops playback. The user was shouting into the microphone. The engine no longer
stops on loud capture with the sidetone off; the howl guard still mutes
the sidetone after 80 ms of loud capture.
**On T1** (`music` session, the new detector and engine): 40 s of shouting
gave no presses, and neither did shouting over loud music. Three real
presses counted 3. The microphone clipped for 1.4 s and 2.1 s in a row;
playback went on, with no fault and no underruns. An earlier session
counted 9 presses where the user remembered "a couple"; they came in a
regular rhythm and were not reproduced. With consent, 9bc3ee1db7eb was
written to flash (SUCCESS; settings sector left alone).

## Transparency back after a shout — 2026-12-21

`music` session, in-ear, starting at +6 dB. The howl guard muted the
sidetone twice and the level came back both times; no faults or underruns.
The user: "all OK, it came back". Both mutes came before the level monitor
started, so the restore times were not logged. With consent, c0654259a911
was written to flash (SUCCESS; settings sector left alone).

`koza_ctl.py stock` does not work in a RAM session (no `KOZA_STANDALONE`):
the request is ignored until the session ends.

## Noise gate on T1 — 2026-12-22

The first attempt recorded the stock T1: the bench refused the `music` image
because its hash was not repinned after the build, and the toggles went
nowhere. The A/B script now stops if Koza does not answer.

Second attempt: `music` session, host microphone volume 38 %, the user
speaking with pauses; the gate toggled every 15 s. The first "on" segment
lowered the pauses by 11 dB, the next two by 0–1 dB. In the pauses,
consecutive 5 ms blocks differed by up to about 2.5 times, and the floor
followed the quietest single block, so ordinary noise held the gate open.
The gate now averages 20 ms and lets the floor settle on quiet windows.
Run offline over the "off" segments of the same recording, it lowers the
quietest tenth of 50 ms windows by 12–13 dB and leaves the loudest 2 %
unchanged. Not yet run on T1.

Third attempt, the fixed gate on T1 (same procedure): the quietest tenth
of 50 ms windows was -73.1, -73.4 and -74.2 dBFS with the gate off and
-85.5, -85.0 and -86.3 dBFS with it on, 12 dB lower in every "on" segment.
The loudest 2 % stayed within 1–2 dB, as the speech varied. The user
listened to the offline version and found it fine ("OK").

With consent, 29b031404c11 (noise gate on by default, settings record
version 2) was written to flash (SUCCESS; settings sector left alone).

## FPU and FFT timing — 2026-12-22

A probe run from the download loader's RAM (code and data at 0x20020000,
about 10.7 KB, no flash access) read the FPU registers, timed FFTs and
copied its results to 0x20026400, which survives a reset. Then it set boot
mode bit 7 and made a global reset; the bench caught the fresh download
loader within its 5 s and read the results with READ.

| Register | Value | Meaning |
|---|---|---|
| MVFR0 | 0x10110021 | single precision, divide, square root |
| MVFR1 | 0x11000011 | FPv4-SP |
| FPCCR | 0xc0000078 | automatic and lazy stacking |
| CPACR | 0x00f00000 | CP10 and CP11 already granted by the loader |

The loader leaves SysTick off (CSR and RVR 0); the probe ran it at the core
clock. The DWT cycle counter stayed at 0 even with DEMCR.TRCENA set. A plain
radix-2 complex FFT (bit reversal, table twiddles, -O2):

| Points | float, cycles | q15, cycles |
|---|---|---|
| 256 | 90,813 | 97,479 |
| 512 | 201,390 | 214,714 |

At about 80 MHz that is 1.1 ms and 2.5 ms for float, about 90 cycles per
butterfly: several times slower than a tuned FFT on a Cortex-M4F usually
runs. The code ran from 0x2002xxxx, fetched over the system bus with the
data; the SRAM's code alias at 0x00200000 was not tried. Koza runs from
0x2000xxxx too.

The first two attempts read nothing: the loader answers one RUN per
session, and READ after it timed out (as noted for the boot primitives);
each left the loader hung until a replug.

## Code alias and the real FFT — 2026-12-22

Same method as above (RAM probe in the download loader, results kept at
0x20026400 across a global reset into the loader). The probe ran the same
functions through their own address and through the SRAM code alias
(0x00200000 + offset):

| Work | 0x2002xxxx | 0x0022xxxx (alias) |
|---|---|---|
| radix-2 float FFT 512 | 203,138 | 158,366 |
| radix-2 q15 FFT 512 | 219,251 | 167,222 |
| register loop, cycles per pass | 6.0 | 3.0 |
| loop with one SRAM load | 12.0 | 10.0 |
| float multiply-add chain | 14.0 | 10.0 |

Fetching code over the system bus costs about a wait state per fetch; the
alias goes over the code bus. Koza runs from 0x2000xxxx, so linking its
code for the alias could speed all of it by roughly 20–50 %; not done yet.

`core/rfft.c`, a 512-point real FFT (a 256-point radix-4 complex FFT plus a
split pass, tables precomputed), cycles per transform, mean of 8:

| | 0x2001xxxx | alias |
|---|---|---|
| forward | 58,501 | 47,610 |
| inverse | 65,707 | 53,904 |

That is 3.4 times faster than the plain radix-2 FFT, and 4.3 times with
the alias. Forward plus inverse every 256 samples (5.3 ms at 48 kHz, 50 %
overlap) is about 100,000 cycles, a quarter of the core at about 80 MHz:
enough room for spectral noise suppression. The output matched the host
build (check sample 85.000).

One run went wrong first: the probe's `.text` was aligned to 8 and started
4 bytes after the load address, so every absolute address was off by 4.
Its timing was close to the right one but the result was wrong, and the
alias stage hung; a watchdog set by the probe brought the loader back
after about 2 s. The probe now pads to the load address. A Unicorn run of
the same binary caught the shift before the next T1 run.

## Spectral noise suppression on T1 — 2026-12-22

RAM session (`music`), spoken speech with pauses into the T1 microphone,
the mode switched every 15 s; levels per 20 ms window, first second after
each switch left out, recording at the host's default microphone volume:

| Segment | Mode | quietest 10 % | median | loudest 2 % (dBFS) |
|---|---|---|---|---|
| 0–15 s | off | −74.6 | −71.6 | −46.4 |
| 15–30 s | spectral | −85.5 | −76.9 | −47.3 |
| 30–45 s | gate | −85.7 | −65.1 | −45.9 |
| 45–60 s | spectral | −80.0 | −65.6 | −42.5 |
| 60–75 s | off | −68.7 | −63.6 | −42.4 |
| 75–90 s | spectral | −78.3 | −63.9 | −42.2 |

Pauses come out 10–11 dB lower than with suppression off, about as low as
the gate; speech peaks are unchanged. The engine reported fault 0,
underruns 0 and drops 0. No sample jumps over 8000 in the recording, no
dropouts inside the segments; each switch to the spectral mode restarts the
capture stream, a 23–27 ms gap. Listening by the user: pending.

**Flash 972260b57fad** (switch f404f2aa17f4 unchanged), 2026-12-22 02:54:
spectral suppression as the default noise mode; written and compared over
all 512 KB, markers and slot A unchanged. After a replug Koza started from
flash with `noise spectral` (the stored settings did not override it, so
the settings sector was not written); engine fault 0, underruns 0, drops 0
in the first live readings. The user chose not to pursue ANC: T1's only
microphone is on the cable, far from the ear.

## 30-minute duplex soak with spectral suppression — 2026-12-22 03:00–03:59

`soak_dry` (output closed, spectral suppression on by default), twice.
Device side both times: engine fault 0, underruns 0, drops 0, about 360,000
RX and 1,800,000 TX blocks. The host checker failed both runs on its
microphone rule (rms never below 1.0 and no run of 48 or more exact zeros):
min rms 0.4, longest zero run 397 and 445 samples. The second run kept the
capture: 1790 s, per-second rms 0.48–1.02 (median) in a quiet room. Every
zero run of 240 samples or more, apart from the 1248 at the stream start,
sits between samples of ±1–2 LSB: the suppressed room noise rounds to
zero, there is no step from a normal level. So no capture gap was seen, but
in a quiet room with suppression on, the checker's zero-run rule cannot
tell a gap from suppressed noise. A device-side count of capture restarts
would; not done yet. The capture file was deleted after the analysis.

## Cleanup, entry in app/, one memory map — 2026-12-22

No T1 run. The lab images, the Renode demo and the early USB stages are
removed (tag `lab-2026-12-22` keeps them). After the removal every
headset and flash image was byte-identical to the previous build. Then, in
separate commits, the entry and the session moved to `app/main.c` and
`app/standalone.c`, the addresses moved to `platform/bes3005/memory_map.h`
with linker checks, and the review fixes went in: the FPU is enabled and
handed back in the platform layer, the suppression's write-back checks the
DMA distance, a request for the noise mode in force no longer restarts the
recording, the millisecond clock no longer jumps back when TIMER0 wraps,
and the firmware counts capture restarts (the bench requires none). These
images differ from the ones run on T1 and need a silent bench run before a
flash write. The flash switch is unchanged (f404f2aa17f4). Simulation and
host checks pass.

## Soaks of the cleaned image and capture restarts — 2026-12-22

T1 on the table, silent (`soak_dry`, 30 minutes, four runs; `dry`, 20 s,
two runs). Engine and analog faults 0, underruns 0, dropped 0 in every
run; about 360,000 RX and 1,800,000 TX blocks per soak. The bench client
recorded 85,920,000 frames in 1790.017 s each time.

The new restart counter read 3 at the end of every soak. Split by cause,
all three were overruns. Reading the live counters every 2 s showed them
between 1794 and 1796 s: after the client had finished recording (1790 s)
and closed ALSA, and before the session ended (1800 s). During the
recording the count stayed 0. Counting an overrun only once the host reads
again did not change this: after the client exits the host goes on
reading, apparently the sound server taking the card. The bench now judges
the counters it reads when the client exits and only notes later restarts.
A 20 s session passed with that check.

## One RAM image on the bench, `koza_ram` — 2026-12-22

The bench now loads `build/koza_ram.bin` (the flash build without
`KOZA_STANDALONE` and `KOZA_SETTINGS`) and ends each session itself with
the leave request (`koza_ctl.py stock`); Koza reconnects once for the final
counters and returns to the loader. The output is open; in the silent modes
the bench turns transparency off and the client plays no tone. T1 on the
table, silent. The flash image of this source is `7a20589ca1ff`; it is not
written yet (flash still holds `044d220c701f`).

- `quick`, 20 s, three runs: engine and analog faults 0, underruns 0,
  dropped 0, capture restarts 0, both enumerations.
- `soak`, 30 min, first run: T1 reconnected at 1577 s; the user had
  replugged it. The cold start went through the switch to Koza from flash,
  as it should.
- `soak`, 30 min, transparency at its start level: no faults, but the
  earbuds on the table fed back (howl guard tripped twice) and three capture
  overruns were already counted when the client exited. When exactly is not
  known: the counters were not read during the run.
- `soak`, 30 min, transparency off, counters read every 30 s: faults 0,
  underruns 0, dropped 0, howl 0, about 358,000 RX and 1,792,000 TX blocks.
  Restarts stayed 0 through the reading at 1772 s; the three overruns appear
  in the read taken right after the client closes (1790 s). The bench now
  reads every 5 s and judges the last reading taken while the client still
  records.

Open: whether feedback in transparency can cause capture overruns during a
recording; the run above cannot tell.

## Flash updates from Koza and tools/flash.py — 2026-12-22

`tools/flash.py` ([flashing.md](../flashing.md)) writes flash through Koza's
HID report 7. Two image slots (0x51000, 0x66000); the switch starts the
newest good one. T1 on the table, silent; flash writes with consent.

- `ram` (no writes): old Koza → stock → `FW_UPDATE` → download loader →
  `koza_ram` at 0x200063f4 with `koza_loader_entry`; it ran clean and read
  the flash through report 7.
- `install`: the switch (31a9f7ffc849) written and read back. The image
  erase then broke the session twice:
  1. the erase check read the whole 4 KB sector uncached in one loop pass;
     DMA channel 1 ran to its terminal count (fault 62). Now 16 words a pass;
     eight erases in a row then took 45 ms each with the audio running;
  2. `koza_ram` started after Koza itself asked for the loader failed its
     analog start (31 with the chip reset mid-session, then 32 after a clean
     teardown), so its session ended after the 2.5 s report window, in the
     middle of the writes. Restart and loader requests now end the session
     first; a session stays up while update commands arrive; the start
     accepts the microphone supply a Koza session left off (0x0014/0x0000).
     The flash Koza started by the restart failed the same way (trail:
     analog 32, cold analog skipped) before this fix.
- With the fixes: `install` wrote 348c347c9489 as sequence 2 into slot 0;
  the warm restart started slot 0 clean, settings kept. `update` from that
  Koza wrote sequence 3 into slot 1; the restart started slot 1 clean.
  `ram` from the flash Koza then ran `koza_ram` with audio, faults 0.

