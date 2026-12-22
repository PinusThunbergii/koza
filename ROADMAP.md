# Koza — roadmap

[About the project](README.md) · [What is known about the hardware](docs/hardware.md) · [From USB to the headphones](docs/playback-path.md) · Revised December 19, 2026

**Koza 0.1.** KZ T1 works as a USB headset on its own firmware from RAM, without the BES SDK: stereo 48 kHz and 44.1 kHz, 16 bit, mono microphone, EQ from the key, your own voice in the headphones. The stock flash is not changed.

**Koza 1.0.** The headset starts by itself after it is plugged in, is configured from an app, updates and recovers.

## What the hardware can do

- One microphone, mono, on the cable ([docs/hardware.md](docs/hardware.md)). Three consequences follow.
- **Transparency** means "hearing your own voice" (sidetone), not the ambient sound as on AirPods. Cable rustle will be audible with any processing.
- **ANC is not feasible**: there are no microphones at the ears. The item is dropped ([ADR 0003](docs/adr/0003-hardware-scope.md)).
- **Noise suppression** makes sense on the recording, for the other party.

## Order of work

1. **Hardware sidetone.** Works on the T1: your own voice is heard through the codec, without the processor ([journal](docs/journal/codec.md#codec-sidetone-on-t1--2026-12-18)). Levels off, +6, +12, +18 dB from the key, start at +12; on howl the protection turns off transparency, not the session. Latency is a property of the codec: bypassing the DAC filters did not reduce it by ear, and the absolute value cannot be measured on the bench. The software monitor was removed ([ADR 0003](docs/adr/0003-hardware-scope.md)).
2. **One `koza-headset` image in the repository.** The firmware run on the T1 is built in koza (`cmake -B build && cmake --build build`, `build/koza_ram.bin` and `build/koza_flash.bin`) without `sed` patches to the koza sources. The bench only loads the ready image (`t1_headset.py`).
   - [x] M1: analog part, continuous codec duplex, USB duplex at 48 kHz, output closed. 20 s on T1 without errors, losses or dropouts ([journal](docs/journal/codec.md#koza-headset-m1-on-t1--2026-12-18)).
   - [x] M2: output opened with the DRE words of this unit. On T1 the tone is audible, no clicks, the voice through sidetone is audible, but the latency is unpleasant ([journal](docs/journal/codec.md#first-listening-run-with-the-output-open-m2--device-94)).
   - [x] M3: USB volume to DAC gain (ceiling −24 dB), transparency from the key (off, +6, +12 dB, LED), HID media keys (double press is Play/Pause, hold is next track), equalizer with preset choice from the host, CMake build. Tested on T1, including by ear. 44.1 kHz postponed: hosts resample audio to 48 kHz themselves. The earlier reason "memory almost exhausted" is wrong: only the start region is tight (5 KB), the main one has 26 KB free, and another 34 KB of RAM is unused (2026-12-22).
3. **Analog output.** Power on and off without clicks, mute, volume, power-up order.
4. **Acceptance 0.1.** 30 minutes of duplex each on Linux and Pixel 7a without dropouts or buffer drift. Linux, output closed: 30 minutes without errors, losses or underruns (2026-12-18, `headset_soak_dry`). Linux through PipeWire (playback and recording as an application does them): 30 minutes without errors, underruns, losses or recording gaps (2026-12-19). 30 cycles of opening and closing streams through PipeWire and 8 USB resets in a row in one session — no errors (2026-12-19). The earlier 1024-frame jumps came from the old bridge firmware and the host side; 30 minutes through PipeWire with Koza from flash and the output open — no errors, underruns or losses (2026-12-21). On the Pixel 7a sound plays since the speaker started to come up enabled (2026-12-21, according to the user); 30 minutes of duplex (music and mic, for example a call) on the Pixel are not yet checked.
5. **Processing.** Recording noise suppression: a noise gate in pauses (−12 dB), on by default (`koza_ctl.py noise off`); on T1 pauses are 12 dB lower, speech is untouched (2026-12-22). No limiter is needed: the input is 16-bit, equalizer presets do not exceed the input peak (test `equalizer`), DAC gain is at most −7.6 dB, so the digital path does not reach full scale (2026-12-19). The mains hum filter on the recording is done and on by default since Dec 21 (saturation after power-on fixed): notches at 50/100/150 Hz and an 80 Hz cutoff by the codec filter, hum lines 13–21 dB lower (2026-12-19). Hum cannot be removed in transparency: it bypasses the codec filters, and it is electrical pickup whose level depends on the hand.
6. **Control.** Settings protocol, HID media keys, gestures. Transparency level, hum filter and mic volume from the host: HID reports 3 and 5, USB control (`tools/koza_ctl.py`, 2026-12-19). Settings (level, preset, hum filter) are saved in flash and survive power-off; holding the T1 key for 2 s or more switches the preset. The in-line key is recognized from the recording: press is Play/Pause, double is next track, hold is transparency, from 2 s is preset; it does not trigger on shouting or loud music (2026-12-21). The press click in transparency cannot be removed in software.
7. **Permanent installation and app.** A permanent USB serial number is done: `KOZA` and the unit's CRC; PipeWire remembers the volume between sessions (2026-12-19). Koza is written to flash and starts at power-on; the stock firmware remains the fallback: `koza_ctl.py stock` or the key at power-on ([standalone-boot.md](docs/standalone-boot.md), 2026-12-20).
8. **Recording latency and USB high speed (2026-12-20–21).** Recording blocks of 5 ms instead of 40: end-to-end latency on the desk is 81.5 ms instead of 142 ms, the rest mostly in the computer's buffers. Volume changes at signal zero crossings, there are no clicks when adjusting (by ear, flash). High speed worked in a separate build `headset_hs_dry` following the stock firmware logic; there is almost no gain for audio, the build was removed on 2026-12-22 (tag `lab-images-2026-12-22`).

## How we test

- `./tools/check.sh` is one command for everything that does not need T1. CI runs it too.
- On T1, counter-based checks with the output closed come first; they need no person.
- Listening is a separate session: one consent, several variants in a row, signals loud from the first time.

## Done

### Base and BES3005 startup
- [x] C17, CMake, sanitizers, Renode, CI. One command builds and checks the project.
- [x] Code from RAM on T1. TIMER0 about 15 985 Hz, core about 80 MHz in the download loader.
- [x] EQ key (GPIO4, IRQ9, wake from WFI), RGB on GPIO1–3.
- [x] Available RAM ranges ([firmware.md](docs/firmware.md)), clocking at cold start (start at power-on), FPU FPv4-SP present (2026-12-22).
- [ ] Power draw and WFI: a USB current tester is needed.

### USB
- [x] TinyUSB without the SDK, DWC2 port, full speed, repeated SETUP after SET_CUR.
- [x] UAC2: stereo out and mono in, 48 and 44.1 kHz, rate switching without a reboot.
- [x] Volume control, mute, EQ and gestures over USB.
- [ ] HID for media keys and a service configuration channel.
- [ ] Repeated USB reset without restarting Koza.

### Audio path
- [x] DMA into the codec digital FIFO, hardware TX and RX rate tracking against USB.
- [x] 30 minutes of digital playback: all 86 400 000 frames in place.
- [x] Live microphone over USB IN, 100-second duplex at 44.1 and 48 kHz.
- [x] Sound through the DAC by ear; silence and noise in pauses are acceptable.
- [ ] Analog output on a dummy load: bias, mute, transients.
- [ ] Long duplex with pauses and codec restart.

### Processing and transparency
- [x] EQ with presets and smooth switching.
- [x] The software microphone monitor worked on T1, but latency and hiss were audible. Replaced by sidetone, code removed (kept in tag `lab-2026-12-18`), history in the [journal](docs/journal/codec.md#local-monitor-prototype).
- [x] Hardware sidetone is audible on T1 (item 1). Volume is not tuned yet.
- [x] Transparency latency: the absolute value cannot be measured on the bench. Bypassing the DAC filters shortens the path to 0.63 ms, but there is no audible difference. The latency remains a property of the codec ([journal](docs/journal/codec.md#listening-comparison-of-the-dac-half-band-bypass--device-38)).
- [ ] Recording noise suppression.

Details of past runs are in the [journal](docs/journal/README.md).
