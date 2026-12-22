# How the koza-headset firmware works

koza-headset is the Koza firmware for the KZ T1 headphones (SoC BES3005). It turns
the T1 into a USB headset: stereo playback and mono recording at 48 kHz, volume
from the host, transparency (sidetone) and media keys from the headset
key.

Status as of 2026-12-20. There are two ways to start. A temporary image in RAM
is loaded and started by the T1 stock download loader from the bench; the session lasts
20 seconds, then T1 returns to the stock firmware. The build
`headset_standalone` is written to flash and starts at T1 power-on through
the switch ([standalone-boot.md](standalone-boot.md)); `koza_ctl.py stock`
returns to stock for this power cycle.
Values in the tables were checked on one T1 unless marked otherwise. Facts about
registers and their sources are collected in [codec-interface.md](codec-interface.md)
and [hardware.md](hardware.md); they are not repeated here.

## Startup and memory

1. The bench (`usbval`, outside the repository) loads one block through the stock download loader
   at address 0x20006000. At the start of the block is the bench watchdog: it
   reboots the T1 if the image has not returned control within about 55 seconds.
2. The entry point `koza_usb_main` (`app/main.c`) is at address 0x20006400
   (`headset.lds`). The caller provides the stack: it is below 0x2000a000. All addresses are
   in `platform/bes3005/memory_map.h`.
3. The load is laid out as follows:

   | Address | Contents |
   |---|---|
   | 0x20006400–0x200077ff | Entry and the code that runs only at start and stop: analog part, DRE, ISPI, engine start and stop |
   | 0x20007800–0x20009fff | Caller's stack (at least 8 KB, checked by the linker) |
   | 0x2000a000–0x20011fff | The rest of the code and constants |
   | 0x20012000–0x2001201f | Gap: the switch writes a copy of its trail here |
   | 0x20012020–0x20017fff | All state. The zeros of variables are part of the image itself: there is no C runtime, nobody clears BSS |
   | 0x20018000–0x2001f7ff | 32 recording slots from the ADC, 5 ms each, 160 ms total (outside the image) |
   | 0x20020100–0x20023eff | Spectral suppression state (`.work`, outside the image) |
   | 0x20026c00–0x20026ea3 | Koza trail in the flash build; next to it, copies of the switch trail |

   The linker checks that the regions do not overlap (`ASSERT` in
   `headset.lds`).

4. Koza does not use interrupts; everything works by polling in one loop.
   The only interrupt is the bench watchdog SysTick every 100 ms: it
   decrements a counter and reboots the T1 when the counter reaches zero.
   The watchdog in `extended_guard.bin` sets 550 ticks (55 s). For long
   sessions the bench writes a deadline based on session length into the same counter.
5. When done, the image returns control to the download loader. The bench asks
   the download loader to reboot, and after about 6 s the T1 enumerates again as
   the stock `be57:0238`.

## The session step by step

`koza_usb_main` → `session` in `app/main.c`; control is in
`platform/bes3005/usb/headset.c`:

1. **Timer and report.** `port_begin` starts timekeeping on TIMER0
   (16 ticks per ms). The `koza_report` report is cleared.
2. **Pads.** `t1_begin` (`boards/kz-t1/pads.c`) checks that the pads are in
   the download loader state, and enables the key pull-up (GPIO4) and the
   LED outputs (GPIO1–3). If the state differs, the session runs without the key and
   LED.
3. **USB.** `port_start` takes over the USB controller, already connected, from
   the download loader (TinyUSB warm start). The FIFOs are not reallocated.
   The device disconnects from the bus for 250 ms, then reconnects as
   `cafe:4b5c` "Koza Duplex" with four interfaces: audio control,
   capture, playback and HID for media keys. USB starts
   before audio: during the 250 ms disconnect, the unserviced DMA chains
   would run out.
4. **Analog part** (`t1_analog_begin`, `boards/kz-t1/analog.c`), in
   order:
   - check that the codec registers are in the download loader state;
   - power on (PMU);
   - check of the headphone unit by the CRC of the calibration record in flash.
     A different unit gives error 36, and the output will not open;
   - write the DRE words of this unit;
   - start the output stage;
   - microphone power and bias;
   - enable DRE.

   Each write is read back; the first mismatch gives an error code.
5. **Engine** (`engine_start`, `platform/bes3005/engine.c`): nine steps
   to start the codec digital part, the resamplers and two DMA channels (see below).
6. **Service loop** until the end of the session (20 s from audio start).
7. **Opening the output.** After 200 ms of operation without errors, `t1_gate(true)`
   opens the analog output: register 0x86, bit 4. If the engine reports an
   error, the output closes at once and the loop ends.
8. **Stop:**
   - disconnect from USB;
   - close the output;
   - DMA plays silence through to the last node;
   - the codec returns to the download loader state;
   - DRE, microphone, output stage and power are turned off;
   - the pads and LED return to their initial state.
9. **If audio did not start,** the device still stays on USB for
   2.5 seconds so that the host can read the error codes (see "Diagnostics").

## Main loop

Each pass of the loop:

| Call | What it does |
|---|---|
| `port_task` | TinyUSB: control requests, playback and recording ISO packets |
| `engine_poll` | Extends the DMA chains, fills playback blocks, checks DMA errors, stop and howl, tracks the TX rate |
| `capture_poll` | Moves recorded samples from the ADC slots to USB, tracks the RX rate |
| `keys` | Polls the key: a press toggles transparency, a double press and a hold queue a media key |
| `media` | Sends a media key over HID: first the press, then the release |

`engine_poll` must be called at least once every 2 ms. On T1 the loop runs
about 80 000 times per second.

## Playback

```
Host → USB OUT 0x02 → 512-frame queue → 48-frame blocks → DMA channel 1
   → codec TX FIFO → TX resampler → DAC → digital gain → output 0x86 → drivers
```

- **USB.** Audio arrives as USB Audio 2.0: stereo PCM16 48 kHz, 48 frames per
  millisecond. `engine_play` puts them into a 512-frame queue. Frames beyond
  capacity are dropped and counted in `dropped`.
- **DMA.** A chain of 16 nodes of 48 frames each; the engine keeps 8 nodes ahead of
  the hardware. The last node is always terminal: if the processor hangs,
  DMA stops instead of repeating old data in a loop.
- **Underrun.** A block is taken from the queue only if it holds 48
  frames. Otherwise a block of zeros plays and the `underruns` counter grows. After
  an underrun, playback waits until the queue again holds 192 frames.
- **Rate tracking.** The codec resampler converts 48 kHz to the codec rate
  with the step from register 0xe8. Every 50 ms the engine takes the average
  queue depth and a PI controller keeps it near 192 frames (4 ms).
  The integral term finds the ratio of the host and codec clocks, on T1
  about +50 ppm. After start the step settles in about 9 seconds.
- **Volume.** The USB control (feature unit) gives 0 to −60 dB in 1 dB steps
  and mute. `volume_dac_word` (`core/volume.c`) converts the volume into the
  DAC digital gain word (0x90/0x94, latched via 0x98):
  - ceiling `KOZA_DAC_CEILING` = 1704 with 4096 = 0 dB (−7.6 dB on the SDK scale): 6 dB above the −25.5 dB ceiling written in this T1's patched stock firmware, on its own scale. With 258 (−24 dB) and 852 (same as stock) full volume was not loud enough; the listener asked for another +6 dB;
  - until the first volume command from the host the sound is muted;
  - −24 dB on the host gives a total of about −48 dB: this is the level that
    was used in all listening sessions.
- **Equalizer.** Each USB packet (48 frames) passes through
  `eq_render` (`core/equalizer.c`) and only then enters the queue. Three
  presets, none exceeding PCM16 full scale:

  | Preset | Output | Sound |
  |---|---|---|
  | 0 flat | x | unchanged |
  | 1 warm | (x + L) / 2 | highs 6 dB quieter |
  | 2 clear | (2x − L) / 3 | lows quieter |

  Here L is the low frequencies (one-pole filter, about 243 Hz).
  - Preset changes are smooth, over 20 ms.
  - A new stream starts with a clean filter history.
  - At startup: flat.
  - The host selects the preset (see "Media keys and HID").
- **DAC filters** are the default ones: bypassing the half-band filters shortened the path by
  0.4–0.7 ms, but changed nothing by ear.

## Recording

```
Mic → bias and gain (analog) → ADC → hum filter (IIR_A) → RX resampler → DMA channel 0
   → slots 32 × 5 ms → 20 bits → mic volume → PCM16 → USB IN 0x81 → host
```

- **Microphone.** Power and bias are set by analog registers 0x73 and 0x79.
  ADC digital gain is register 0x84, 4096 = 0 dB (in the stock firmware
  table 409 is −20 dB; the engine simulation starts with it). No analog gain control was found: the PGA fields from the
  SDK do not change the recording on this chip ([codec-interface.md](codec-interface.md), section 9).
- **DMA.** A chain of 8 nodes, one per slot of length `KOZA_CAPTURE_MS`
  (5 ms; before Dec 20 it was 40 ms); the engine keeps 6 nodes ahead. Words
  are 32-bit; the ADC sample is the low 20 bits.
- **Headroom and latency.** Only completed blocks go to USB. Reading
  starts when `CAPTURE_TARGET` packets are collected (two blocks, but at least
  20 ms), and the RX rate controller holds this headroom. Recording latency is about
  the headroom plus half a block: at 40 ms it was about 100 ms, at 5 ms about 22 ms.
- **Mains hum filter.** The codec filter on the mic (IIR_A, channel 0)
  with four stages from `core/mic_filter.c`: an 80 Hz low cut (2nd-order
  Butterworth) and notches at 50, 100 and 150 Hz with a Q of 5. The engine writes
  the stages to codec memory +0x3000 before enabling IIR_A (0xe0); the mic goes
  through the filter at bit 30 of register 0x84. On from the start of the session; HID report 5
  turns it off and on: `tools/koza_ctl.py hum off|on`. The IIR block
  processes all 8 stages, whatever the counter is set to, so
  the engine writes all 8, the unused ones with b0 = 1.0. Before Dec 21 random
  memory remained there, and after power-on recording went into saturation
  (error 68). In the morning on T1 the line
  50 Hz line in the recording is 21 dB lower, 100 Hz 15 dB, 150 Hz 13 dB, the speech
  band is unchanged. The filter does not affect transparency: transparency takes the signal
  before the filter.
- **Mic volume.** The USB control (feature unit 8 between the mic and the
  stream) gives −60 to +20 dB in 1 dB steps and mute. The gain is applied when
  converting the 20-bit sample to PCM16 (`mic_pcm`, `core/mic_pcm.h`): sample ×
  gain / 65536 with saturation. 0 dB is the earlier level (upper 16 bits with
  0x84 = 0 dB), with +20 dB of headroom on top: a recording in a quiet room is about 6 units
  RMS at 0 dB and about 70 at +20. The firmware starts at 0 dB, but the host
  may restore its own value: after the range change PipeWire set
  the saved 100 %, that is, +20 dB. Register 0x84 is not
  touched, so the mic volume does not change transparency. From the host:
  `tools/koza_ctl.py mic -10`, `mic mute`, `mic unmute`.
- **USB.** `capture_poll` delivers mono PCM16 in packets of 48 samples per
  millisecond.
- **Rate tracking.** The RX step (register 0xec) changes with the number of
  unread packets: target 80, that is about 80 ms in the slots, correction within
  ±26 steps. The update goes through the `ADC_PHASE_UPD` bit (0xe4,
  bit 8). `ADC_EN` was used before, and the recording clicked 25 times per second.
- **Recording latency** to the host is about 80 ms. It does not affect
  transparency: transparency runs inside the codec.

## Transparency (sidetone)

- **How it works.** The codec itself mixes the ADC signal into the DAC; the processor
  takes no part in this. The level is set by bits 3–7 of register 0x80:
  gain 36 − 2·code dB, code 31 is off.
- **Key.** A short press cycles through the levels.
  - A press counts 0.3 s after release: we wait to see whether a
    second press follows.
  - Bounce is filtered out over 20 ms (`core/button.c`); presses are recognized by
    `core/gesture.c`.

  | Level | 0x80 | LED |
  |---|---|---|
  | Off | 0x10ff | off |
  | +6 dB | 0x107f | blue |
  | +12 dB, at start | 0x1067 | green |
  | +18 dB | 0x104f | red |

  The level can also be set from the host: HID report 3 (0–3), `tools/koza_ctl.py level 6`. The key keeps working from whatever level was set.
  +18 dB was first removed (in quiet, +6 and +12 dB are more convenient), then returned: under
  loud music +12 dB is not enough. If the howl protection turned off
  transparency, the level becomes "off" and the LED goes out.
- **Latency** of transparency is audible at all levels; at +6 dB it is "tolerable, but
  I'd like it shorter". The absolute latency could not be measured on the bench.
  Bypassing the filters did not reduce it by ear. We found no other latency settings in this
  codec.

## Media keys and HID

- **Gestures** are recognized by `core/gesture.c`:
  - double press: a second press within 0.3 s after releasing the
    first;
  - hold — the key was held from 0.65 to 2 s; counted on
    release;
  - long hold — the key is held for 2 s; counted immediately, releasing
    after it does nothing.
- **What it does:**
  - double press: Play/Pause (usage 0xcd);
  - hold — next track (0xb5);
  - long hold — next equalizer preset in a cycle (flat,
    warm, clear). This way the preset changes even where there is no `koza_ctl.py`,
    for example on Android.

  HID consumer control report on interface 3, endpoint 0x82, polled
  every 10 ms. Each action is two reports: press and release. If
  the previous report has not been taken yet, sending waits for the next loop pass.
- **FIFO.** Endpoint 0x82 uses FIFO TX2 from the fixed
  layout (32 words). A normal endpoint open in TinyUSB
  would redistribute the FIFO, so the patch `third_party/tinyusb-patches/0002` renames
  it. In its place `dcd_edpt_open` from `ep0_status.inc` runs: it
  opens only 0x82 and only with the expected layout.
- **The equalizer preset** is HID feature report 2: one byte, 0–2.
  The host reads and writes it over EP0. Media keys go in
  report 1. `tools/koza_ctl.py` reads and selects the preset via hidraw:
  `tools/koza_ctl.py eq warm`.
- **Linux** detects the interface as the input device "Koza Duplex".
  By default the hidraw node is accessible only to root. `koza_ctl.py` needs
  a udev rule:
  `KERNEL=="hidraw*", ATTRS{idVendor}=="cafe", ATTRS{idProduct}=="4b5c", TAG+="uaccess"`.

## Protections

- **The output opens only under three conditions:**
  - first, 200 ms of engine operation without errors;
  - the headset unit is identified by its calibration;
  - DRE is on.

  We always try to close the output, even after an error.
- **Howl.** Without the processor in the loop, feedback is possible only through
  transparency. If two consecutive 40 ms capture blocks contain
  a sample above half of ADC full scale while transparency is on, the engine turns
  it off and the music keeps playing; the count of such turn-offs is in the upper 16 bits
  the `howl` word. If transparency is already off, a loud recording does not stop
  the engine: a shout into the mic held full scale for about a second and
  cut off the music (T1, 2026-12-21). A loop through the host is the
  host's business, as with any headset. Error 68 is left only for
  a failed codec write when transparency is turned off.
- **Transparency return.** If the guard turned transparency off, it
  returns to the previous level once the mic is quiet for 2 s: not a single sample
  at half scale or above (`core/sidetone_guard.c`). If the guard trips again
  within 10 s of the return, it counts as a real howl. After
  three such times transparency stays off until the user
  picks a level.
- **DMA stall.** If TX has not advanced within 20 ms, that is error 67.
  Terminal nodes ensure that DMA stops rather than looping.
- **Read-back after write.** Every write to the codec and the analog section
  is read back. A mismatch is an error code; the first code is kept.
- **Stop order** is the reverse of startup. The download loader words are restored
  only when the path is quiet. Registers are checked for the download loader state both
  before startup and after.
- **The bench watchdog** reboots the T1 if the image does not return.

Error codes:

| Codes | Where |
|---|---|
| 30–38 | Analog section startup: ISPI, download loader state, PMU, output stage, mic, unit check (36), DRE |
| 40, 41 | Opening and closing the output |
| 42–47 | Analog section stop |
| 47–58 | Engine startup: mic gain, configuration check (48), download loader state (49), DMA and resampler startup steps |
| 60, 61 | Writing the RX or TX step |
| 62–65 | DMA: error or unexpected completion, lost position, chain extension |
| 66 | Chains did not finish playing at stop |
| 67 | TX stalled |
| 68 | Howl |
| 69–71 | Changing filters, DAC gain or transparency while running |
| 72 | Hum filter stages were not written to codec memory or IIR_A did not turn on |
| 73 | The codec did not accept turning the hum filter on or off |

Code 47 occurs twice: in the engine and in the analog section. These are different
events; they go into different report words.

## Diagnostics

The counters are served by string descriptor 5 (`headset_counters`): 14
hexadecimal words separated by spaces. No descriptor refers to it;
it is read by index. The bench reads it at the start of a session and in a short
reconnect after the end:

| No. | Word |
|---|---|
| 1 | First engine error |
| 2 | First analog section error |
| 3 | Capture blocks (40 ms each) |
| 4 | Playback blocks (1 ms each) |
| 5 | Underruns: count (up to 255) \| number of the last one << 8 |
| 6 | Dropped frames |
| 7 | TX step adjustments |
| 8 | Average queue depth over the last period |
| 9 | Current TX step, Q30 |
| 10 | Longest run of capture blocks near full scale (howl) |
| 11 | Schedule step number (diagnostic builds) \| equalizer preset << 16 |
| 12 | Loop passes |
| 13 | DAC gain word |
| 14 | Double presses << 24 \| holds << 16 \| presses << 8 \| transparency level (0xff: no pads) |

No more words fit: the string descriptor length is set by one
byte, checked by `_Static_assert`. The same report sits in memory in
`koza_report` and is available to the simulation after the session.

The serial number (string 4, `headset_serial`) is permanent: `KOZA` and the CRC
of the T1 unit's calibration record, for example `KOZAa0fd56f6`. It must stay
unchanged for two reasons: on a bus reset the host rereads the serial
number and treats the device as new if it changed, and PipeWire uses it to name
nodes and store volume. On T1 the mic volume set through PipeWire
in one session was restored in the next. `koza_ctl.py mic`, when PipeWire
is running, sets the volume through the PipeWire node (`wpctl`), so it is also
kept; without PipeWire it writes to ALSA directly. Volume written to ALSA
bypassing PipeWire is not remembered by it.

**Diagnostic image `headset_peek`** (and `_dry`) adds HID report 4:
reading and writing codec words (0x40300000–0x4030ffff), the first CMU words, the
GPIO output word (LEDs, for marking segments while listening) and, at address
0x50000000 | page << 10 | register << 2, analog registers: reading any
on pages 0 and 1, writing only the mic words p0 0x66, 0x67 and p1 0x73,
0x79. The tool is `tools/koza_peek.py`. Working images have no report 4.

## Recording noise suppression

A simple noise gate on the recording to the host (`core/noise_gate.c`). Since
2026-12-22 it is on by default. Turned off with `koza_ctl.py noise off`
(HID report 6); the choice is saved in flash with the other settings.
Version 1 settings records (without this field) get the default, and new ones
are written as version 2.

- **Measurement.** Each 5 ms recording block is measured before
  the volume control: the mean absolute value.
- **Noise floor.** The level is averaged over 20 ms: this is the period of 50 Hz mains
  hum, and on average noise blocks differ little from it. The floor drops
  quickly (1/16 of the difference per block), and rises at 3.4 dB per second, so it
  stays near the quietest windows in pauses. The first version dropped the floor at once
  to the quietest block. Noise blocks differed almost 3 times, and the gate on
  T1 almost never closed (2026-12-22).
- **Opening.** A 20 ms level 3 times above the floor (+9.5 dB) or a single block
  6 times above (+15.6 dB) opens the gate. The next block, if already written,
  is counted too, so the start of a word is not cut off.
- **Closing.** 200 ms after the last loud block the recording
  is attenuated by 12 dB, at about 1 dB per 5 ms. Gain changes once per
  millisecond in small steps, without clicks.

This is not spectral suppression: noise under speech remains, the gate removes it
only in pauses.

### Spectral suppression (mode 2)

`koza_ctl.py noise spectral` (HID report 6 = 2; 0 is off, 1 is gate). Since
2026-12-22 this is the default mode; the setting saved in flash takes precedence over
the default. The module is `core/spectral_ns.c` on
`core/rfft.c` (real 512-point FFT: complex radix-4 on 256 and
spectrum split).

- **Frames.** A recording block of 240 samples (5 ms) is the hop. A frame is two blocks
  (480 samples) with a square-root Hann window, zero-padded to 512.
  Recording is delayed by one block, 5 ms.
- **Noise.** In each of the 257 bands the noise is the minimum of the smoothed power. It
  rises at 2 dB/s, and if no new minimum came for 1 s, at 10 dB/s.
  So a steady tone (fan, hum, a long note) sinks to the floor in about
  3–4 s. The first 20 frames are taken as noise.
- **Gain.** Wiener, by decision-directed SNR (weight 0.96), not below
  0.25 (−12 dB, as with the gate).
- **Where it runs.** In the main loop, in `capture_poll`, one step per
  call: 16 steps per block (FFT parts, four batches of bands, inverse FFT,
  overlap-add). The result is written back into the DMA slot of the
  block it belongs to. So volume, the gate and muting on a
  key press read it as ordinary codec words. Packets wait for
  ready blocks: the recording margin (20 ms) is enough for this. If processing
  falls behind by more than 30 slots or DMA reaches a slot that is still
  to be overwritten, the stream starts over, as on an overflow.
- **Dropout check.** In silence, the suppressed room noise rounds to
  exact zeros, and the "no zeros longer than 1 ms" rule in `headset_check` gives
  a false alarm. So the firmware itself counts the recording stream restarts
  (`capture_restarts`, the upper 16 bits of the "fifo" word in the counters), the bench
  requires zero, and `headset_check` with `HEADSET_SUPPRESSED` only prints
  levels.
- **FPU.** These two files are built with `-mfloat-abi=softfp
  -mfpu=fpv4-sp-d16`, the rest is as before. `session` in `app/main.c` first
  thing enables CP10/CP11 (`fpu_enable`, `platform/bes3005/fpu.h`), and at the
  end restores CPACR and clears CONTROL.FPCA, so that the bench loader
  gets back the state it left. `capture_init` builds the tables
  (about 3.4 million cycles, done before USB).
- **Memory.** The state (14.6 KB) lives outside the image, in free SRAM from
  0x20020100 (`.work` in `headset.lds`), below the copies of the switch trail at
  0x2001fff0 and 0x20023f00. The image itself leaves a 32-byte gap at
  0x20012000: the switch writes the trail there after it has checked the copy.
  Code lies below this address, state above.
- **Time on T1** (download loader, about 80 MHz): a block takes 196 thousand cycles from
  0x2001xxxx, 159 thousand through the code mirror. That is 40–50 % of the core.
- **Limitation.** On switching to mode 2 the recording stream
  restarts: 23–27 ms are lost.

## In-line key

The in-line key shorts the mic. It has no wire of its own, and
the firmware recognizes it from the recording (`core/mic_key.c`, tests in
`tests/mic_key_test.c`):

- **Press**: a jump from noise to above +20000 in less than two
  samples, then a smooth decay: 32 samples in a row above +6000.
- **Hold**: the recording is flat.
- **Release**: a sample below −12000, with bounce. For 200 ms after
  release a new press is not counted.

Samples are read in the main loop from every RX DMA block, and in the active
block up to where DMA has written. So the key works even when
the host is not recording the mic.

| Gesture | What it does |
|---|---|
| press | Play/Pause |
| double press | next track |
| hold 0.65–2 s | next transparency level |
| hold from 2 s | next equalizer preset |

- **Muting.** While the key is pressed and for 300 ms after release, recording to the host
  is muted and transparency is off. So clicks do not reach the other party, and
  the release click does not reach the ears.
- **Limitation.** The press click is audible in transparency mode. Transparency
  in the codec takes the signal before the sample reaches memory, and the program
  turns it off only after the click. Without transparency there is no click.
- **Counter.** Presses are counted in bits 8–15 of word 10 of the live counters.

## Settings in flash

The flash build (`headset_standalone`) and the test RAM build
`headset_settings` remember settings after power is removed:

- the transparency level chosen with the key or from the host (switching off
  by howl protection is not saved);
- the equalizer preset;
- hum filter on the recording;
- recording noise suppression (since record version 2, 2026-12-22).

Other RAM builds do not touch flash.

- **Where.** Sector 0x7c000–0x7cfff, free in the stock copy, right below
  the codec calibration (0x7d000). The bench `koza_flash.py` does not erase it and
  does not compare it with the copy.
- **Format** (`core/settings.c`, tests in `tests/settings_test.c`). A log
  of 16-byte records: magic `KS` with a version, packed values, their
  complement and CRC-32. A new record goes into the first erased slot; at
  start the last intact one is taken. Records with a bad CRC or values out of
  range are skipped; a record half-written when power was lost is skipped
  too. When 256 slots are used, the sector is erased, and the log starts
  over: one erase per 256 changes.
- **When.** 3 s after the last change, if the values differ
  from the stored ones. Writing proceeds in steps of the main loop (`settings_poll`):
  an erase or write command is only started, then the loop once per
  pass reads the flash status. Erasing 4 KB takes tens of milliseconds and
  does not stop sound. After writing, the slot is read back through
  the uncached address 0x38000000.
- **Failure.** If the controller is not in a mode the driver knows
  (continuous read or multi-line commands), or three writes in a row did not
  read back, or flash did not become free within 1 s, writing is disabled until the end
  of the session. Sound does not depend on this.
- **Driver** — `platform/bes3005/flash.c`. It repeats the sequence
  of the bench utility, tested on T1 ([codec-interface.md](codec-interface.md)),
  and refuses to work with addresses outside the settings sector.
- **Report.** The high byte of word 10 of the live counters: bit 0 — settings
  read, bit 1 — controller in a known mode, bit 2 — writing
  disabled, bits 3–7 — how many writes were made (up to 31).

## Builds

CMake builds all images, target `headset_images`. It is run by
`tools/check-usb.sh`; TinyUSB 0.21.0 is the submodule `third_party/tinyusb`, the patches are applied by `cmake/tinyusb.cmake`.

| Image | What it does |
|---|---|
| `headset` | Output closed (M1) |
| `headset_out` | Working build: output open, transparency, volume, key, media |
| `headset_out_dry` | Same, but the output does not open. For quiet checks on the T1 |
| `headset_long_dry`, `headset_soak_dry` | Like `headset_out_dry`, but with 5- and 30-minute sessions |
| `headset_music` | Like `headset_out`, but with a 10-minute session: for listening from a regular player |
| `headset_peek`, `_dry` | Diagnostics: register access over HID report 4, 5-minute session |
| `headset_latency`, `_dry` | Diagnostics: a schedule of filter modes for measuring latency on the desk |
| `headset_ab`, `_dry` | Diagnostics: A/B listening to filters |
| `headset_settings` | Like `headset_out`, but with settings in flash, 5-minute session: checking settings writes from RAM |
| `headset_standalone` | Build for flash: starts by itself, with settings in flash |

Builds differ by macros: `KOZA_HEADSET_OUTPUT`, `KOZA_GATE_MS`,
`KOZA_HEADSET_LATENCY`, `KOZA_HEADSET_AB` and `KOZA_SESSION_MS`.

## Verification

- **`./tools/check.sh`** — host tests, ARM build, simulation.
  No T1.
  - `sim/headset.py` runs the whole image in Unicorn on a model of the codec, DMA,
    analog section and pads. Scenarios: closed output, analog section
    error, DMA stall, open output, two key presses,
    volume, gestures and HID reports, diagnostic build schedules.
  - The simulation models neither sound nor USB timing.
- **On the T1** (bench `usbval/t1_headset.py`):
  - first a quiet `_dry` run checked by counters;
  - then listening, only with the listener's consent.

  Results are recorded in `docs/journal/codec.md`.

## Code

| File | Layer | Purpose |
|---|---|---|
| `app/main.c` | application | Entry `koza_usb_main`, session, main loop, end-of-session analysis |
| `app/standalone.c` | application | Start from flash: watchdog, ATTEMPT bit, trail |
| `platform/bes3005/usb/headset.c` | application | Transparency, keys, media, filter, noise, settings, volume, report |
| `platform/bes3005/memory_map.h` | SoC | Memory map: RAM and flash, for C, the linker and Python |
| `platform/bes3005/fpu.h` | SoC | Enabling the FPU and returning its state to the caller |
| `platform/bes3005/usb/duplex.c` | USB | USB Audio 2.0 and HID descriptors, OUT receive, IN transmit, interface requests, sending media keys |
| `platform/bes3005/usb/ep0_status.inc` | USB | Code added to the copy of the DWC2 driver: EP0 status, opening 0x82 |
| `platform/bes3005/usb/speaker.c` | USB | Feature units: volume and mute of the speaker and the mic |
| `platform/bes3005/usb/capture_pcm.c` | USB | ADC slots → PCM16 → USB, RX step |
| `platform/bes3005/usb/port.c` | USB | Time for TinyUSB, controller warm start, connection |
| `platform/bes3005/engine.c` | SoC | Codec and DMA: startup, chains, queue, TX step, howl, stop |
| `platform/bes3005/ispi.c` | SoC | Internal bus to the analog section and PMU |
| `boards/kz-t1/analog.c` | board | Power, output stage, mic, output 0x86 |
| `boards/kz-t1/dre.c`, `calibration.c` | board | DRE words of this unit, calibration check by CRC |
| `boards/kz-t1/pads.c`, `io.c` | board | Pads, key, LED |
| `core/volume.c`, `mic_pcm.h`, `button.c`, `gesture.c`, `equalizer.c`, `rx_rate.h`, `tx_rate.h` | core | Pure logic without registers, with host tests |
| `tools/koza_ctl.py` | host | Equalizer preset, transparency level and hum filter over hidraw; mic volume over ALSA; `stock` — exit to stock from the flash build |
| `tools/koza_peek.py` | host | Reading and writing registers in the `headset_peek` image |
| `core/mic_pcm.h`, `core/mic_filter.c` | core | Mic volume during conversion to PCM16; hum filter stages |

## Not yet done

- **Other T1 units.** The output opens only on the headset whose
  calibration the image knows.
- **44.1 kHz.**
- **Headroom in the start and code regions.** About 0.6 KB is free in `.entry`,
  4.4 KB in the code region and 16 KB in the state region; about 9 KB more of SRAM
  past the `.work` region. The code is not yet linked for the fast SRAM alias
  (`docs/hardware.md`).
- **Checks on the T1** with live presses (media keys) and by ear
  (equalizer).
- **A noise level report** for the mic and the output. The source of the rustle with
  the output open has not been found.
- **A silent press of the in-line key in transparency mode**: the click
  passes through the codec transparency before the program sees it.
- **The causes of the four times Koza dropped off the bus** in the 2026-12-21 session with the output open
  (220–483 s). The firmware did not disconnect from the bus; in the next session
  there were no dropouts.
- **The cause of a single queue underrun** in the 2026-12-18 session: in eight
  quiet runs after it there were no underruns.
