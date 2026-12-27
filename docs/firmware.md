# How the koza-headset firmware works

koza-headset is the Koza firmware for the KZ T1 headphones (SoC BES3005). It
turns the T1 into a USB headset: stereo playback at 44.1 to 384 kHz in 16, 24
or 32 bits and mono recording at 48 kHz,
volume from the computer, transparency (sidetone) and media keys from the
headphone key.

State as of 2026-12-22. There are two ways to start it. The `koza` build is
written to flash and starts when the T1 powers on, through the switch
([standalone-boot.md](standalone-boot.md)); `koza_ctl.py stock` returns to the
stock firmware for this power-on. The `koza_ram` build is loaded into RAM and
started by the T1 stock download loader from the bench; the session lasts until
the bench sends the same `stock` request, then Koza returns to the loader.
Values in the tables were checked on one T1 unless marked otherwise. Register
facts and their sources are collected in [codec-interface.md](codec-interface.md)
and [hardware.md](hardware.md); they are not repeated here.

## Start and memory

1. The bench (`usbval`, outside the repository) loads one block at address
   0x20006000 through the stock download loader. The block starts with the
   bench watchdog: it resets the T1 if the image has not returned control in
   about 55 seconds.
2. The entry point `koza_usb_main` (`app/main.c`) is at address 0x20006400
   (`headset.lds`). The caller provides the stack: it is below 0x2000a000. All
   addresses are in `platform/bes3005/memory_map.h`.
3. The layout is:

   | Address | Contents |
   |---|---|
   | 0x20006400–0x200077ff | Entry and the code that runs only at start and stop: analog part, DRE, ISPI, engine start and stop |
   | 0x20007800–0x20009fff | Caller's stack (at least 8 KB, checked by the linker) |
   | 0x2000a000–0x20011fff | The rest of the code and constants |
   | 0x20012000–0x2001201f | Gap: the switch writes a copy of its trail here |
   | 0x20012020–0x20017fff | All state. Variable zeros are part of the image itself: there is no C runtime, nobody clears BSS |
   | 0x20018000–0x2001f7ff | 32 ADC capture slots of 5 ms, 160 ms in total (outside the image) |
   | 0x20020100–0x20023eff | Spectral suppression state (`.work`, outside the image) |
   | 0x20026c00–0x20026ea3 | Koza trail in the flash build; copies of the switch trail next to it |

   The linker checks that the regions do not overlap (`ASSERT` in
   `headset.lds`).

4. Koza uses one interrupt, USB: the DWC2 controller and TinyUSB, with the
   audio, HID and update callbacks, run from it. Everything else runs by
   polling in one loop, which takes the USB interrupt off around the queues
   both share. At high speed an isochronous endpoint must be served every
   125 us microframe, which the loop cannot promise. On the bench the
   watchdog SysTick is the other interrupt every 100 ms: it decrements a
   counter and resets the T1 when the counter reaches zero. The watchdog in
   `extended_guard.bin` sets 550 ticks (55 s). For long sessions the bench
   writes a deadline based on the session length into the same counter.
5. When done, the image returns control to the loader. The bench asks the
   loader to reboot, and after about 6 s the T1 enumerates again as the stock
   `be57:0238`.

## Session step by step

`koza_usb_main` → `session` in `app/main.c`; control is in
`platform/bes3005/usb/headset.c`:

1. **Timer and report.** `port_begin` starts timekeeping on TIMER0 (16 ticks
   per ms). The `koza_report` report is cleared.
2. **Pads.** `t1_begin` (`boards/kz-t1/pads.c`) checks that the pads are in the
   loader state and enables the key pull-up (GPIO4) and the LED outputs
   (GPIO1–3). If the state differs, the session runs without the key and the
   LED.
3. **USB.** `port_start` takes over the USB controller, already connected, from
   the loader (TinyUSB warm start). The FIFOs are not reallocated. The device
   disconnects from the bus for 250 ms, then reconnects as `cafe:4b5c` "Koza
   Duplex" with four interfaces: audio control, recording, playback and HID for
   the media keys. USB starts before audio: during the 250 ms disconnect, DMA
   chains without service would run out.
4. **Analog part** (`t1_analog_begin`, `boards/kz-t1/analog.c`), in order:
   - check that the codec registers are in the loader state;
   - power on (PMU);
   - check the headphone unit by the CRC of the calibration record in flash. A
     different unit is error 36, the output will not open;
   - write this unit's DRE words;
   - start the output stage;
   - microphone power and bias;
   - enable DRE.

   Every write is read back; the first mismatch gives an error code.
5. **Engine** (`engine_start`, `platform/bes3005/engine.c`): nine steps to start
   the digital part of the codec, the resamplers and two DMA channels (see
   below).
6. **Service loop** until the session ends (20 s from audio start).
7. **Output open.** After 200 ms of operation without errors, `t1_gate(true)`
   opens the analog output: register 0x86, bit 4. If the engine reports an
   error, the output closes at once and the loop ends. After 0.8 s of digital
   silence the output closes and the first sound opens it again (see "DRE and
   the output in silence" below).
8. **Stop:**
   - disconnect from USB;
   - close the output;
   - DMA plays silence up to the last node;
   - the codec returns to the loader state;
   - DRE, microphone, output stage and power are turned off;
   - pads and LED return to their initial state.
9. **If audio did not start,** the device still stays on USB for 2.5 seconds so
   the computer can read the error codes (see "Diagnostics").

## Main loop

USB is not in the loop: control requests and the playback and recording
packets are served in the USB interrupt (`usb/port.c`), which puts played
blocks on the engine's queue and takes recorded blocks from capture's.

Each pass of the loop:

| Call | What it does |
|---|---|
| `engine_poll` | Extends the DMA chains, fills playback blocks, checks for DMA errors, stall and howl, adjusts the TX rate |
| `capture_poll` | Moves recorded samples from the ADC slots to USB, adjusts the RX rate |
| `keys` | Polls the T1 key: a tap selects the next preset, a hold the next transparency level |
| `media` | Sends the media key over HID: first the press, then the release |

`engine_poll` must be called at least once every 2 ms. On the T1 the loop runs
about 80 000 times per second.

## Playback

```
Host → USB OUT 0x02 → 1024-frame queue → 48-frame blocks → DMA channel 1
   → codec TX FIFO → TX resampler → DAC → digital gain → output 0x86 → drivers
```

- **USB.** Audio arrives as USB Audio 2.0, one packet every microframe:
  stereo at 44.1, 48, 88.2, 96, 176.4, 192, 352.8 or 384 kHz (clock 4), in
  16 bits (alternate setting 1), 24 bits in 3 bytes (2) or 32 bits (3). The
  interrupt unpacks each packet to 24-bit frames (`struct frame24`), runs the
  equalizer on them and `engine_play` puts them into a 1024-frame queue.
  Frames beyond capacity are dropped and counted in `dropped`. The DAC takes
  24 bits in 32-bit DMA words (mode 9); it is a 20-bit DAC.
- **DMA.** A chain of 16 nodes of 48 frames; the engine keeps 8 nodes ahead of
  the hardware. The last node is always terminal: if the processor hangs, DMA
  stops instead of looping over old data.
- **Underrun.** A block is taken from the queue only if it holds 48 frames.
  Otherwise a block of zeros plays and the `underruns` counter grows. After an
  underrun, playback waits until the queue fills to its target again: 192
  frames at 48 kHz, scaled with the rate up to 512.
- **Rate adjustment.** The codec resampler converts the stream rate to the
  codec rate with a step from register 0xe8 (`rate_config`: the 48 or 44.1 kHz
  step divided by 1, 2, 4 or 8; above 48 kHz the DAC skips interpolation
  stages instead, see `docs/codec-interface.md`). Every 50 ms the engine takes the mean queue
  depth and hands it to the drift tracker (`core/tx_drift.c`), which works the
  way the stock firmware's does: it notes the depth at a baseline and changes
  the step only when the depth has moved 10 frames (at 48 kHz) from it. The
  new step is the clock ratio measured over that interval plus a pull towards
  the target of at most 20 ppm inside 1 ms of it; further away the pull brings
  the queue back in about 2 s. Then a new baseline starts. Between corrections
  the step stays fixed. The earlier PI controller wrote the step about six
  times a second (874 writes in 150 s on T1, 2026-12-27); a steady host now
  sees a handful of writes a minute (host model in `tests/tx_drift_test.c`).
  The queue may settle some way off the 192-frame target; the pull keeps it
  within about 1 ms of it.
- **Volume.** The USB control (feature unit) gives 0 to −60 dB in 1 dB steps
  and mute. `volume_dac_word` (`core/volume.c`) converts the volume into the DAC
  digital gain word (0x90/0x94, latched through 0x98):
  - ceiling `DAC_CEILING` = `VOLUME_MAX` = 211700 on the SDK scale
    (4096 = 0 dB), +22 dB over the stock firmware's own full volume (16100).
    The ceilings 258, 852 (the patched stock cap), 1704, 4096 and 16100 were
    each too quiet at full volume; the listener raised it by ear in steps,
    with no audible clipping on music (T1, 2026-12-24). A −30 dBFS tone
    stepped 4096 → 8192 → 16100 rose in clean steps. The analog PA gain
    field (p0 0x68 bits 4–5, per the SDK) changed nothing audible at 0–3.
    Measured with the earbud held at the microphone, 1 kHz: a −20 dBFS
    tone rose with the gain 1704 → 4096 → 16100 → 66944 → 211700 by
    5, 10, 9 and 8 dB (the lowest step near the noise), and a 0 dBFS tone
    at 211700 came 18 dB above the −20 dBFS one, its 2 kHz harmonic
    42–45 dB down and 3 kHz near the noise: no clipping at the ceiling.
    So the SDK's 4096 = 0 dB is not full scale on this path. Bit 20
    (GAIN_SEL) changed nothing audible at a fixed gain. Why 1704 was heard
    as normal on 2026-12-19 is not known: the older builds were not
    measured this way;
  - the speaker's range is 0 to −80 dB, and the firmware applies a quarter
    of the host's attenuation, so the output spans 0 to −20 dB. Linux maps
    its percent cubically: 2% and below gives −20 dB, 10% −15 dB, 20%
    −10 dB, 50% −5 dB. With the full −60 dB the low percents were too quiet;
  - audio is muted until the first volume command from the computer;
  - the listening tests before 2026-12-24 ran at the old ceiling: −24 dB on
    the computer gave about −48 dB overall.
- **Equalizer.** Each USB packet (48 frames) goes through `eq_render`
  (`core/equalizer.c`) before it enters the queue. Three presets, none of them
  exceeds the PCM16 scale:

  | Preset | Output | Sound |
  |---|---|---|
  | 0 flat | x | unchanged |
  | 1 warm | (x + L) / 2 | highs 6 dB quieter |
  | 2 clear | (2x − L) / 3 | lows quieter |

  Here L is the low frequencies (one-pole filter, about 243 Hz).
  - Preset changes are smooth, over 20 ms.
  - A new stream starts with a clean filter history.
  - At start: flat, or in the flash build the stored preset.
  - A change lights the LED for 1 s: flat white, warm yellow, clear cyan
    ([controls.md](controls.md)).
  - The computer selects the preset (see "Media keys and HID").
- **DAC filters** are the default ones: bypassing the half-band filters
  shortened the path by 0.4–0.7 ms but changed nothing audible.

## Recording

```
Microphone → bias and gain (analog) → ADC → hum filter (IIR_A) → RX resampler → DMA channel 0
   → slots 32 × 5 ms → 20 bits → mic volume → PCM16 → USB IN 0x81 → host
```

- **Microphone.** Power and bias are set by analog registers 0x73 and 0x79.
  ADC digital gain is register 0x84, 4096 = 0 dB (in the stock firmware table
  409 is −20 dB; the engine simulation starts with it). No analog gain control
  was found: the PGA fields from the SDK do not change the recording on this
  chip ([codec-interface.md](codec-interface.md), section 9).
- **DMA.** A chain of 8 nodes, one per slot of length `CAPTURE_MS` (5 ms; before
  Dec 20 it was 40 ms); the engine keeps 6 nodes ahead. Words are 32-bit; the
  ADC sample is the low 20 bits.
- **Margin and latency.** Only completed blocks go to USB. Reading starts when
  `CAPTURE_TARGET` packets have accumulated (two blocks, but no less than
  20 ms), and the RX rate controller holds this margin. Recording latency is
  about the margin plus half a block: about 100 ms at 40 ms, about 22 ms at
  5 ms.
- **Mains hum filter.** The codec filter on the microphone (IIR_A, channel 0)
  with four stages from `core/mic_filter.c`: an 80 Hz low cut (2nd-order
  Butterworth) and notches at 50, 100 and 150 Hz with Q of 5. The engine
  writes the stages into codec memory +0x3000 before enabling IIR_A (0xe0); the
  microphone goes through the filter by bit 30 of register 0x84. It is on from
  the start of the session; HID report 5 turns it off and on:
  `tools/koza_ctl.py hum off|on`. The IIR block processes all 8 stages whatever
  the counter says, so the engine writes all 8, the unused ones with b0 = 1.0.
  Before Dec 21 random memory remained there, and after power-on the recording
  saturated (error 68). In the morning on the T1 the 50 Hz line in the
  recording was 21 dB lower, 100 Hz 15 dB, 150 Hz 13 dB, the speech band
  unchanged. The filter does not affect transparency: transparency takes the
  signal before it.
- **Microphone volume.** The USB control (feature unit 8 between the microphone
  and the stream) gives −60 to +20 dB in 1 dB steps and mute. The gain is
  applied when the 20-bit sample is converted to PCM16 (`mic_pcm`,
  `core/mic_pcm.h`): sample × gain / 65536 with saturation. 0 dB is the
  previous level (the top 16 bits with 0x84 = 0 dB), with +20 dB of headroom
  on top: recording in a quiet room is about 6 units RMS at 0 dB and about 70
  at +20. The firmware starts at 0 dB, but the computer may restore its own
  value: after the range change PipeWire set the saved 100 %, that is +20 dB.
  Register 0x84 is not touched, so the microphone volume does not change
  transparency. From the computer: `tools/koza_ctl.py mic -10`, `mic mute`,
  `mic unmute`.
- **USB.** `capture_poll` sends mono PCM16 in packets of 48 samples per
  millisecond.
- **Rate adjustment.** The RX step (register 0xec) changes with the number of
  unread packets: target 80, that is about 80 ms in the slots, correction
  within ±26 steps. The update goes through the `ADC_PHASE_UPD` bit (0xe4,
  bit 8). `ADC_EN` was used before, and the recording clicked 25 times per
  second.
- **Recording latency** to the computer is about 80 ms. It does not affect
  transparency: transparency runs inside the codec.

## Transparency (sidetone)

- **How it works.** The codec itself mixes the ADC signal into the DAC; the
  processor takes no part in it. The level is set by the bit 3–7 field of
  register 0x80: gain 36 − 2·code dB, code 31 is off.
- **Key.** Holding the T1 key for 0.65 s cycles through the levels; it acts
  at once, while the key is still down ([controls.md](controls.md)).
  - Debounce takes 20 ms (`core/button.c`); `core/gesture.c` recognizes the
    presses.

  | Level | 0x80 | LED |
  |---|---|---|
  | Off | 0x10ff | off |
  | +6 dB | 0x107f | blue |
  | +12 dB, at start | 0x1067 | green |
  | +18 dB | 0x104f | red |

  The level can also be set from the computer: HID report 3 (0–3),
  `tools/koza_ctl.py level 6`. The key continues from whatever level was set.
  +18 dB was first removed (in silence +6 and +12 dB are more comfortable),
  then brought back: under loud music +12 dB is not enough. If the howl
  protection turned transparency off, the level becomes "off" and the LED goes
  dark.
- **Latency** of transparency is audible at all levels; at +6 dB it is
  "tolerable, but I'd like less". The absolute latency could not be measured
  on the bench. Bypassing the filters did not reduce it audibly. We found no
  other latency settings in this codec.

## Media keys and HID

- **Gestures** are recognized by `core/gesture.c`:
  - tap: counts 0.3 s after the release, when no second press followed;
  - double press: the second press within 0.3 s after the first is released;
  - hold: the key is held for 0.65 s; counts at once.
- **What they do** ([controls.md](controls.md)):
  - T1 key: a tap selects the next equalizer preset (flat, warm, clear), a hold
    the next transparency level. It sends no media keys.
  - In-line key: a tap is Play/Pause (usage 0xcd), a hold next track (0xb5).
    A double press does nothing: the second press often falls in the 200 ms
    after a release that the detector skips.

  HID consumer control report on interface 3, endpoint 0x82, polled every
  10 ms. Each action is two reports: press and release. If the previous report
  has not been collected yet, sending waits for the next loop pass.
- **FIFO.** Endpoint 0x82 uses the TX2 FIFO from the fixed layout (32 words).
  The normal endpoint open in TinyUSB would reallocate the FIFOs, so the patch
  `third_party/tinyusb-patches/0002` renames it. In its place `dcd_edpt_open`
  from `ep0_status.inc` runs: it opens only 0x82 and only with the expected
  layout.
- **Equalizer preset** is HID feature report 2: one byte, 0–2. The computer
  reads and writes it over EP0. Media keys go in report 1. `tools/koza_ctl.py`
  reads and selects the preset through hidraw: `tools/koza_ctl.py eq warm`.
- **Linux** detects the interface as the input device "Koza Duplex". The hidraw
  node is accessible only to root by default. `koza_ctl.py` needs a udev rule:
  `KERNEL=="hidraw*", ATTRS{idVendor}=="cafe", ATTRS{idProduct}=="4b5c", TAG+="uaccess"`.

## DRE and the output in silence

The codec's DAC DRE (dynamic range enhancement) lowers the analog gain on
quiet signals and raises the digital gain to match. As in the stock firmware,
DRE_EN is set before the output first opens and stays set for the whole
session. In silence it lowers the analog stage by about 10 dB (the stock
words: two steps, 0 and 15, with step 15 compensated by +9.89 dB).

Also as in the stock firmware, the output gate closes after 0.8 s of digital
silence and opens again with the first non-zero block. With DRE_EN set
neither change clicks (docs/codec-interface.md, section 5a). It stays open
while the sidetone (transparency) is on.

While the DAC runs Koza also keeps two bit sets the stock firmware keeps:
DAC_CFG (0x8c) bits 30–31 and 0x98 bits 3–4 (SDK DC_UPDATE, written with each
gain latch). Neither changed the burst on pure tones; with both, starting a
sound after the gate closed no longer clicked, and the click at the close
became as quiet as the stock firmware's (T1, by ear, 2026-12-26).

History (T1, by ear):
- 2026-12-25: with DRE on, the end of each note of a pure tone had a short,
  decaying burst of hiss. It did not depend on rate, volume or the playback
  rate step. For a day Koza kept DRE off while playing.
- 2026-12-26: with DRE off, the hiss in silence and in quiet passages was
  clearly louder than on the stock firmware. None of these removed the burst
  on pure tones: the stock's DAC reset (0x48 bit 3), its DAC_CFG bits 30–31
  or its 0x98 bits 3–4. The stock firmware, heard with the same files, has
  the same burst on pure tones, the same hiss as Koza with DRE, and no hiss
  about a second after the sound stops. Music was clean on both.
- 2026-12-27: with the stock-style drift correction, DRE off while playing
  still had clearly more hiss at low volume than the patched stock firmware.
  DRE on for the whole session, with the silence gate, is the stock behaviour
  and the default again.
- The stock analysis behind this is outside the repository (the bench notes);
  the facts used are in docs/codec-interface.md.

## Protections

- **The output opens only under three conditions:**
  - first, 200 ms of engine operation without errors;
  - the headphone unit is recognized by its calibration;
  - DRE is enabled.

  We always try to close the output, even after an error.
- **Howl.** With no processor in the loop, feedback is possible only through
  transparency. If two consecutive 40 ms recording blocks contain a sample
  above half the ADC scale and transparency is on, the engine turns it off and
  the music keeps playing; the number of such turn-offs is in the top 16 bits
  of the `howl` word. If transparency is already off, a loud recording does not
  stop the engine: shouting into the microphone held full scale for about a
  second and cut the music off (T1, 2026-12-21). A loop through the computer is
  the computer's business, as with any headset. Error 68 remains only for a
  failed codec write when turning transparency off.
- **Transparency restore.** If the protection turned transparency off, it
  returns to the previous level when the microphone has been quiet for 2 s: not
  one sample from half scale up (`core/sidetone_guard.c`). If the protection
  triggers again within the first 10 s after the restore, this counts as real
  howl. After three such times transparency stays off until the user selects a
  level.
- **DMA stall.** If TX has not advanced in 20 ms, that is error 67. Terminal
  nodes guarantee that DMA stops rather than loops.
- **Read after write.** Every write to the codec and the analog part is read
  back. A mismatch is an error code; the first code is kept.
- **Stop order** is the reverse of start. The loader words are restored only
  when the path has gone quiet. Registers are checked for the loader state both
  before start and after.
- **The bench watchdog** resets the T1 if the image does not return.

Error codes:

| Codes | Where |
|---|---|
| 30–38 | Analog part start: ISPI, loader state, PMU, output stage, microphone, unit check (36), DRE |
| 40, 41 | Output open and close |
| 42–47 | Analog part stop |
| 47–58 | Engine start: microphone gain, configuration check (48), loader state (49), DMA and resampler start steps |
| 60, 61 | RX or TX step write |
| 62–65 | DMA: error or unexpected completion, position loss, chain extension |
| 66 | Chains did not finish playing at stop |
| 67 | TX stalled |
| 68 | Howl |
| 70–71 | DAC gain change, transparency change during operation |
| 72 | Hum filter stages not written to codec memory or IIR_A not enabled |
| 73 | Codec did not accept turning the hum filter on or off |

Code 47 occurs twice: in the engine and in the analog part. These are different
events; they go into different report words.

## Diagnostics

The counters are returned by string descriptor 5 (`headset_counters`): 14
hexadecimal words separated by spaces. No descriptor refers to it; it is read
by number. The bench reads it at the start of the session and in a short
reconnect after the end:

| # | Word |
|---|---|
| 1 | First engine error |
| 2 | First analog part error |
| 3 | Recording blocks (40 ms each) |
| 4 | Playback blocks (1 ms each) |
| 5 | Underruns: count (up to 255) \| block number of the last << 8 |
| 6 | Dropped frames |
| 7 | TX step writes (drift corrections) |
| 8 | Mean queue depth over the last period |
| 9 | Current TX step, Q30 |
| 10 | Longest run of recording blocks at the edge of scale (howl) |
| 11 | Schedule step number (diagnostic builds) \| equalizer preset << 16 |
| 12 | Loop passes |
| 13 | DAC gain word |
| 14 | Double presses << 24 \| holds << 16 \| presses << 8 \| transparency level (0xff: no pads) |

No more words fit: the string descriptor length is one byte, checked by
`_Static_assert`. The same report is kept in memory in `koza_report` and is
available to the simulation after the session.

The serial number (string 4, `headset_serial`) is constant: `KOZA` and the CRC
of the T1 unit's calibration record, for example `KOZAa0fd56f6`. It must stay
unchanged for two reasons: on a bus reset the computer rereads the serial
number and treats the device as new if it changed, and PipeWire names nodes by
it and stores volume. On the T1 the microphone volume set through PipeWire in
one session was restored in the next. `koza_ctl.py mic` with PipeWire running
sets the volume through the PipeWire node (`wpctl`), so it is kept as well;
without PipeWire it writes to ALSA directly. Volume written to ALSA bypassing
PipeWire is not remembered by it.

There is no HID report 4: it was used by the diagnostic image `headset_peek`
(codec register access), removed Dec 22 (tag `lab-images-2026-12-22`).

## Recording noise suppression

A simple noise gate on the recording to the computer (`core/noise_gate.c`).
Since 2026-12-22 it is on by default. It is turned off with
`koza_ctl.py noise off` (HID report 6); the choice is saved in flash along with
the other settings. Settings records of version 1 (without this field) get the
default, and new ones are written as version 2.

- **Measurement.** Each 5 ms recording block is measured before the volume
  control: the mean absolute value.
- **Noise floor.** The level is averaged over 20 ms: this is the period of the
  50 Hz mains hum, and on average noise blocks differ little from it. The floor
  falls quickly (1/16 of the difference per block) and rises at 3.4 dB per
  second, so it stays near the quietest windows in pauses. The first version
  dropped the floor at once to the quietest block. Noise blocks differed by
  almost 3 times, and the gate on the T1 almost never closed (2026-12-22).
- **Opening.** A 20 ms level 3 times above the floor (+9.5 dB) or one block
  6 times above it (+15.6 dB) opens the gate. The next block, if it is already
  recorded, is taken into account too, so the start of a word is not cut off.
- **Closing.** 200 ms after the last loud block the recording is attenuated by
  12 dB, at about 1 dB per 5 ms. The gain changes once per millisecond in small
  steps, without clicks.

This is not spectral suppression: noise under speech remains; the gate removes
it only in pauses.

### Spectral suppression (mode 2)

`koza_ctl.py noise spectral` (HID report 6 = 2; 0 is off, 1 is the gate).
Since 2026-12-22 this is the default mode; a setting saved in flash takes
precedence over the default. The module is `core/spectral_ns.c` on top of
`core/rfft.c` (a 512-point real FFT: a 256-point complex radix-4 and spectrum
splitting).

- **Frames.** A 240-sample recording block (5 ms) is the hop. A frame is two
  blocks (480 samples) with a square-root Hann window, zero-padded to 512.
  Recording is delayed by one block, 5 ms.
- **Noise.** In each of the 257 bands the noise is the minimum of the smoothed
  power. It rises at 2 dB/s, and at 10 dB/s if no new minimum has come for 1 s.
  So a steady tone (fan, hum, a long note) sinks into the floor in about 3–4 s.
  The first 20 frames are treated as noise.
- **Gain.** Wiener, from a "decision-directed" SNR (weight 0.96), no lower than
  0.25 (−12 dB, as with the gate).
- **Where it is computed.** In the main loop, in `capture_poll`, one step per
  call: 16 steps per block (FFT parts, four portions of bands, inverse FFT,
  overlap-add). The result is written back into the DMA slot of the block it
  belongs to. So the volume, the gate and the mute on key press read it as
  ordinary codec words. Packets wait for finished blocks: the recording margin
  (20 ms) is enough for this. If processing falls behind by more than 30 slots
  or DMA reaches a slot that is still to be overwritten, the stream starts over,
  as on an overflow.
- **Gap check.** In silence, suppressed room noise rounds down to exact zeros,
  and the "no zeros for longer than 1 ms" rule in `headset_check` gives a false
  alarm. So the firmware itself counts recording stream restarts
  (`capture_restarts`, the top 16 bits of the "fifo" word in the counters), the
  bench requires zero, and `headset_check` with `HEADSET_SUPPRESSED` only
  prints the levels.
- **FPU.** These two files are built with `-mfloat-abi=softfp
  -mfpu=fpv4-sp-d16`; the rest is as before. `session` in `app/main.c` first
  enables CP10/CP11 (`fpu_enable`, `platform/bes3005/fpu.h`), and at the end
  restores CPACR and clears CONTROL.FPCA so that the bench loader gets back the
  state it left. `capture_init` builds the tables (about 3.4 million cycles,
  done before USB).
- **Memory.** The state (14.6 KB) lies outside the image, in free SRAM from
  0x20020100 (`.work` in `headset.lds`), below the switch trail copies at
  0x2001fff0 and 0x20023f00. In the image itself a 32-byte gap is left at
  0x20012000: the switch writes its trail there after it has checked the copy.
  Code is below this address, state above it.
- **Time on the T1** (loader, about 80 MHz): a block takes 196 thousand cycles
  from 0x2001xxxx, 159 thousand through the code mirror. That is 40–50 % of the
  core.
- **Limitation.** When switching to mode 2 the recording stream starts over:
  23–27 ms are lost.

## In-line key

The in-line key shorts the microphone. It has no separate wire, and the
firmware recognizes it from the recording (`core/mic_key.c`, tests in
`tests/mic_key_test.c`):

- **Press**: a jump from noise to a level above +20000 in less than two
  samples, then a smooth decay: 32 consecutive samples above +6000, and none
  above 6000 from 20 ms to 40 ms after the jump. With the hum filter off the
  decay is slow, about 9500 at 10 ms: the check started at 10 ms until
  2026-12-22, and no press was recognized then.
- **Hold**: the recording is flat.
- **Release**: a sample below −12000, with bounce. For 200 ms after the release
  a new press does not count.

Samples are read in the main loop from each RX DMA block; in the active block,
up to where DMA has written. So the key works even when the host is not
recording the microphone.

| Gesture | What it does |
|---|---|
| press | Play/Pause |
| hold 0.65 s | next track |

- **Muting.** While the key is pressed and for 300 ms after release, the
  recording to the host is muted and transparency is off. This way the clicks
  do not reach the other party, and the release click does not reach the ears.
- **Limitation.** The press click is audible in transparency mode. Transparency
  in the codec takes the signal before the sample reaches memory, and the
  program turns it off only after the click. Without transparency there is no
  click.
- **Counter.** Presses are counted in bits 8–15 of word 10 of the live
  counters.

## Settings in flash

The flash build (`koza`) remembers settings after power-off:

- the transparency level selected by the key or from the computer (a turn-off
  by the howl protection is not saved);
- the equalizer preset;
- the hum filter on the recording;
- recording noise suppression (since record version 2, 2026-12-22).

The RAM build `koza_ram` does not touch flash.

- **Where.** Sector 0x7c000–0x7cfff, free in the stock copy, right below the
  codec calibration (0x7d000). `tools/flash.py` does not erase it: the firmware
  does not let report 7 write to this sector.
- **Format** (`core/settings.c`, tests in `tests/settings_test.c`). A log of
  16-byte records: the `KS` magic with the version, packed values, their
  complement and CRC-32. A new record goes into the first erased slot; at start
  the last intact one is taken. Records with a bad CRC or out-of-range values
  are skipped; so is a record half-written when power was lost. When all 256
  slots are used, the sector is erased and the log starts over: one erase per
  256 changes.
- **When.** 3 s after the last change, if the values differ from the saved
  ones. The write proceeds in main loop steps (`settings_poll`): the erase or
  write command is only started, then the loop reads the flash status once per
  pass. Erasing 4 KB takes tens of milliseconds and does not stop the audio.
  After the write the slot is read back through the uncached address
  0x38000000.
- **Failure.** If the controller is not in a mode the driver knows (continuous
  read or multi-line commands), or three writes in a row did not read back, or
  the flash did not become free within 1 s, writing is disabled until the end
  of the session. Audio does not depend on this.
- **Driver**: `platform/bes3005/flash.c`. It repeats the sequence of the bench
  utility, checked on the T1 ([codec-interface.md](codec-interface.md)), and
  refuses to work with addresses outside the settings sector.
- **Report.** The top byte of word 10 of the live counters: bit 0, settings
  read; bit 1, controller in a known mode; bit 2, writing disabled; bits 3–7,
  how many records were written (up to 31).

## Builds

`cmake -B build && cmake --build build` (more in
[CONTRIBUTING.md](../CONTRIBUTING.md)). TinyUSB 0.21.0 is the submodule
`third_party/tinyusb`; `cmake/tinyusb.cmake` applies the patches.

| Image | What it does |
|---|---|
| `koza` → `koza_flash.bin` | Flash build: starts through the switch, watchdog, ATTEMPT bit, settings in flash |
| `koza_ram` | The same from RAM for the bench, without settings in flash; the `stock` request ends the session |
| `switch` | The switch in slot B |

Writing to flash: `tools/flash.py` ([flashing.md](flashing.md)), HID report 7.

Diagnostic builds (register access, filter schedules for latency measurement
and A/B listening, memory test, high speed, quiet and long variants) were
removed on 2026-12-22; they are in the tag `lab-images-2026-12-22`.

## Verification

- **`./tools/check.sh`**: host tests, ARM build, simulation. No T1.
  - `sim/headset.py` runs the whole image in Unicorn on a model of the codec,
    DMA, analog part and pads. Scenarios: closed output, analog part error, DMA
    stall, open output, two key presses, volume, HID gestures and reports,
    start from flash.
  - The simulation models neither audio nor USB timing.
- **On the T1** (bench `usbval/t1_headset.py`, image `koza_ram`):
  - `quick` (20 s), `long` (5 min), `soak` (30 min), `resets` (bus resets): the
    client plays no tone, the check is by the counters;
  - `music` (10 min): volume −24 dB, audio from an ordinary player, only with
    the listener's consent.

  Results are recorded in `docs/journal/`.

## Code

| File | Layer | Purpose |
|---|---|---|
| `app/main.c` | application | Entry `koza_usb_main`, session, main loop, wrap-up at the end |
| `app/standalone.c` | application | Start from flash: watchdog, ATTEMPT bit, trail |
| `platform/bes3005/usb/headset.c` | application | Transparency, keys, media, filter, noise, settings, volume, report |
| `platform/bes3005/memory_map.h` | SoC | Memory map: RAM and flash, for C, the linker and Python |
| `platform/bes3005/fpu.h` | SoC | Enabling the FPU and returning its state to the caller |
| `platform/bes3005/usb/duplex.c` | USB | USB Audio 2.0 and HID descriptors, OUT receive, IN transmit, interface requests, sending media keys |
| `platform/bes3005/usb/ep0_status.inc` | USB | Code appended to the copy of the DWC2 driver: EP0 status, opening 0x82 |
| `platform/bes3005/usb/speaker.c` | USB | Feature units: speaker and microphone volume and mute |
| `platform/bes3005/usb/capture_pcm.c` | USB | ADC slots → PCM16 → USB, RX step |
| `platform/bes3005/usb/port.c` | USB | Time for TinyUSB, controller warm start, connection |
| `platform/bes3005/engine.c` | SoC | Codec and DMA: start, chains, queue, TX step, howl, stop |
| `platform/bes3005/ispi.c` | SoC | Internal bus to the analog part and the PMU |
| `boards/kz-t1/analog.c` | board | Power, output stage, microphone, output 0x86 |
| `boards/kz-t1/dre.c`, `calibration.c` | board | This unit's DRE words, calibration check by CRC |
| `boards/kz-t1/pads.c`, `io.c` | board | Pads, key, LED |
| `core/volume.c`, `mic_pcm.h`, `button.c`, `gesture.c`, `equalizer.c`, `rx_rate.h`, `tx_rate.h` | core | Pure logic without registers, with host tests |
| `tools/koza_ctl.py` | host | Equalizer preset, transparency level and hum filter through hidraw; microphone volume through ALSA; `stock` ends the session (from flash: to the stock firmware) |
| `core/mic_pcm.h`, `core/mic_filter.c` | core | Microphone volume in the PCM16 conversion; hum filter stages |

## Not done yet

- **Other T1 units.** The output opens only on a headphone whose calibration
  the image knows.
- **Headroom in the code region.** The code runs at the fast SRAM alias
  (`docs/hardware.md`); about 1.5 KB is free in the 32 KB code region, the
  constants sit after the state. At 352.8/384 kHz the USB interrupt takes up
  to three quarters of the core with a non-flat preset (16-bit, the costliest
  unpacking), and the spectral suppression gives way to the gate while it
  lasts (`SPECTRAL_MAX_PLAY_HZ`, capture_pcm.c). With the microphone open
  that was too much: from flash the session ended at the start of 384/32
  every time, with flat it did not (2026-12-24). So above 192 kHz the
  equalizer is bypassed (`EQ_MAX_HZ`, duplex.c); the preset stays selected
  for the lower rates.
- **Checks on the T1** with live presses (media keys) and by ear (equalizer).
- **A noise level report** for the microphone and the output. The source of the
  hiss with the output open has not been found.
- **A silent in-line key press in transparency mode**: the click passes through
  the codec's transparency before the program sees it.
- **The cause of Koza's four drop-offs from the bus** in the 2026-12-21 session
  with the output open (220–483 s). The firmware did not disconnect from the
  bus; in the next session there were no drop-offs.
- **The cause of one queue underrun** in the 2026-12-18 session: in eight quiet
  runs after it there were no underruns.
