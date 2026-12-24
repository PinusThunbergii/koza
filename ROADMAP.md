# Koza — roadmap

[About the project](README.md) · [What is known about the hardware](docs/hardware.md) · [From USB to the earphones](docs/playback-path.md) · Revised December 19, 2026

**Koza 0.1.** The KZ T1 works as a USB headset on its own firmware from RAM, without the BES SDK: stereo 48 kHz and 44.1 kHz, 16 bit, mono microphone, EQ from the key, your own speech in the earphones. The stock flash is not changed.

**Koza 1.0.** The headset starts by itself after it is plugged in, is configured from an app, updates and recovers.

## What the hardware can do

- There is one microphone, mono, on the cable ([docs/hardware.md](docs/hardware.md)). Three things follow from this.
- **Transparency** means "hearing your own voice" (sidetone), not the ambient sound as on AirPods. Cable rustle will be audible with any processing.
- **ANC cannot be done**: there are no microphones at the ears. The item is dropped ([ADR 0003](docs/adr/0003-hardware-scope.md)).
- **Noise suppression** makes sense on the recording, for the other party.

## Work order

1. **Hardware sidetone.** Works on T1: your own voice is heard through the codec, without the processor ([journal](docs/journal/codec.md#codec-sidetone-on-t1--2026-12-18)). Levels off, +6, +12, +18 dB from the key, starting at +12; on howl the guard turns off transparency, not the session. The delay is a property of the codec: bypassing the DAC filters did not reduce it by ear, and the absolute delay cannot be measured on the bench. The software monitor is removed ([ADR 0003](docs/adr/0003-hardware-scope.md)).
2. **One `koza-headset` image in the repository.** The firmware that runs on T1 is built in koza (`cmake -B build && cmake --build build`, `build/koza_ram.bin` and `build/koza_flash.bin`) without `sed` patches to the koza sources. The bench only loads the finished image (`t1_headset.py`).
   - [x] M1: analog part, continuous codec duplex, USB duplex at 48 kHz, output closed. 20 s on T1 with no errors, losses or gaps ([journal](docs/journal/codec.md#koza-headset-m1-on-t1--2026-12-18)).
   - [x] M2: output open with this unit's DRE words. On T1 the tone is heard, no clicks, the voice is heard through sidetone, but the delay is unpleasant ([journal](docs/journal/codec.md#first-listening-run-with-the-output-open-m2--device-94)).
   - [x] M3: USB volume on the DAC gain (ceiling set by ear, +22 dB over the stock full volume, 2026-12-24), transparency from the key (off, +6, +12 dB, LED), media keys over HID (double press is Play/Pause, hold is next track), equalizer with the preset chosen from the host, build through CMake. Checked on T1, including by ear. 44.1 kHz is deferred: hosts resample the sound to 48 kHz themselves. The earlier reason "memory almost exhausted" is wrong: only the start region is tight (5 KB), the main region has 26 KB free, and another 34 KB of RAM are unused (2026-12-22).
3. **Analog output.** Turning on and off without clicks, mute, volume, power-up order.
4. **0.1 acceptance.** 30 minutes of duplex each on Linux and the Pixel 7a with no gaps and no buffer drift. Linux, output closed: 30 minutes with no errors, losses or underruns (2026-12-18, `headset_soak_dry`). Linux through PipeWire (playback and recording as an application does them): 30 minutes with no errors, underruns, losses or recording breaks (2026-12-19). 30 cycles of opening and closing the streams through PipeWire and 8 USB resets in a row in one session, with no errors (2026-12-19). The earlier jumps of 1024 frames came from the old bridge firmware and from the host side; 30 minutes through PipeWire with Koza from flash and the output open, with no errors, underruns or losses (2026-12-21). On the Pixel 7a sound plays since the speaker started to come up enabled (2026-12-21, as reported by the user); Playback and recording on the Pixel work, as reported by the user (2026-12-24); not timed against the 30 minutes.
5. **Processing.** Recording noise suppression: spectral suppression, on by default, with a noise gate in pauses (−12 dB) as the alternative (`koza_ctl.py noise off|on|spectral`); with the gate on T1 pauses are 12 dB lower and speech is untouched (2026-12-22). A limiter is not needed so far: the equalizer presets do not exceed the input peak (test `equalizer`), and at the playback ceiling a 0 dBFS tone does not clip, measured at the microphone (2026-12-24). The mains hum filter on the recording is done and on by default since 2026-12-21 (the saturation after power-up is fixed): notches at 50/100/150 Hz and an 80 Hz cut by the codec filter, hum lines 13–21 dB lower (2026-12-19). In transparency the hum cannot be removed: it bypasses the codec filters, and it is electrical pickup whose level depends on the hand.
6. **Control.** Settings protocol, HID media keys, gestures. Transparency level, hum filter and microphone volume from the host: HID reports 3 and 5, a USB control (`tools/koza_ctl.py`, 2026-12-19). Settings (level, preset, hum filter) are saved to flash and survive power-off; holding the T1 key for 2 s or longer switches the preset. The in-line key is recognized from the recording; shouting and loud music do not trigger it (2026-12-21). Keys now: the T1 key taps the preset (the LED shows it for 1 s) and holds the transparency level; the in-line key presses Play/Pause and holds next track ([controls](docs/controls.md)). The press click in transparency cannot be removed in software.
7. **Permanent install and app.** A permanent USB serial number is done: `KOZA` and the unit's CRC, PipeWire remembers the volume between sessions (2026-12-19). Koza is written to flash and starts at power-up, the stock firmware stays as a fallback: `koza_ctl.py stock` or the key at power-up ([standalone-boot.md](docs/standalone-boot.md), 2026-12-20).
8. **Recording latency and USB high speed (2026-12-20–21).** Recording blocks of 5 ms instead of 40: end-to-end latency on the desk 81.5 ms instead of 142 ms, the rest is mostly in the host's buffers. Volume changes at a zero crossing of the signal, no clicks when adjusting (by ear, flash). High speed is in the product build since 2026-12-23: served from the USB interrupt, audio every microframe, playback at 44.1 to 384 kHz in 16, 24 and 32 bits, written to flash and started cold at 480 Mbit/s (PR #5).

## Playback modes

| | Koza offers | What the T1 hardware does with it |
|---|---|---|
| Rates | 44.1, 48, 88.2, 96, 176.4, 192, 352.8, 384 kHz | The codec clock stays 24 MHz; above 48 kHz the DAC skips interpolation stages (OSR, HBF3) instead of resampling. Played clean on T1 at every rate (counters); not yet listened to |
| Formats | 16, 24 (3-byte) and 32 bits | Everything goes to the DAC as 24 bits; the DAC itself is 20-bit. 32-bit input keeps its top 24 bits |
| Microphone | mono 16-bit, 48 kHz | One mono microphone on the cable |
| Processing | Volume at every rate, EQ presets up to 192 kHz | Above 192 kHz the EQ is bypassed and the recording uses the gate instead of the spectral suppression (CPU): the EQ at 384 kHz with the microphone open ended the session (2026-12-24) |

What is not known: the analog bandwidth of the output, so whether
anything above 20 kHz reaches the earphones at all.

## How we test

- `./tools/check.sh` is one command for everything that does not need T1. CI runs the same command.
- On T1, counter-based checks with the output closed come first; they need no person.
- Listening is a separate session: one consent, several variants in a row, signals loud from the first time.

## Done

### Base and BES3005 bring-up
- [x] C17, CMake, sanitizers, Renode, CI. One command builds and checks the project.
- [x] Code from RAM on T1. TIMER0 about 15,985 Hz, core about 80 MHz in the download loader.
- [x] EQ key (GPIO4, IRQ9, wake from WFI), RGB on GPIO1–3.
- [x] Available RAM ranges ([firmware.md](docs/firmware.md)), clocking at cold start (start at power-up), the FPv4-SP FPU is present (2026-12-22).
- [ ] Power draw and WFI: needs a USB current tester.

### USB
- [x] TinyUSB without the SDK, DWC2 port, full speed, repeated SETUP after SET_CUR.
- [x] UAC2: stereo out and mono in, 48 and 44.1 kHz, rate switching without a reboot.
- [x] Volume control, mute, EQ and gestures over USB.
- [x] HID for media keys and a service configuration channel (HID reports, `tools/koza_ctl.py`, `tools/flash.py`).
- [x] Repeated USB reset without restarting Koza: 8 in a row at full speed (2026-12-19) and at high speed, each back at 480 Mbit/s and playing 48/16 and 384/32 with no faults or underruns (2026-12-24).

### Audio path
- [x] DMA into the codec's digital FIFO, hardware TX and RX rate tracking against USB.
- [x] 30 minutes of digital playback: all 86,400,000 frames in place.
- [x] Live microphone through USB IN, duplex for 100 seconds at 44.1 and 48 kHz.
- [x] Sound through the DAC by ear, silence and noise in pauses are acceptable.
- [ ] Analog output on a dummy load: offset, mute, transients.
- [ ] Long duplex with pauses and codec restarts.

### Processing and transparency
- [x] EQ with presets and smooth switching.
- [x] The software microphone monitor worked on T1, but delay and hiss were audible. Replaced by sidetone, code removed (kept in tag `lab-2026-12-18`), history in the [journal](docs/journal/codec.md#local-monitor-prototype).
- [x] Hardware sidetone is heard on T1 (item 1). The volume is not tuned yet.
- [x] Transparency delay: the absolute delay cannot be measured on the bench. Bypassing the DAC filters shortens the path to 0.63 ms, but there is no difference by ear. The delay remains a property of the codec ([journal](docs/journal/codec.md#listening-comparison-of-the-dac-half-band-bypass--device-38)).
- [x] Recording noise suppression: spectral by default, the gate as the alternative (item 5).

Details of past runs are in the [journal](docs/journal/README.md).
