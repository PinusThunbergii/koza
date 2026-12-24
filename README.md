# Koza

Koza is an independent USB audio firmware for BES3005 devices. The first
target is the KZ Acoustics T1 headset. It builds without the BES SDK or any
private research material.

Reading the code for the first time: [docs/code-tour.md](docs/code-tour.md)
(route, entry point, memory map).

## Status

Koza runs on T1 as a USB headset, started from flash at power-up:

- stereo playback at 44.1 to 384 kHz in 16, 24 or 32 bits and mono
  capture at 48 kHz over USB high speed;
- transparency (the codec sidetone) in four levels, with a howl guard;
- three EQ presets, a mains hum filter, and noise reduction of the
  recording (spectral suppression by default, or a level gate);
- the T1 key (tap: preset, hold: transparency) and the in-line key on the
  cable (tap: Play/Pause, hold: Next Track); the LED shows the level and,
  for 1 s after a change, the preset ([docs/controls.md](docs/controls.md));
- settings kept in flash; updates over USB without opening the headset.

The stock firmware stays in flash as a fallback. It starts when the T1 key
is held at power-up, or by itself when Koza fails to start
([docs/standalone-boot.md](docs/standalone-boot.md)).

Checked on one T1 only, under Linux, plus a short check on Android. More in
[what the firmware does](docs/firmware.md), [what is known about the
hardware](docs/hardware.md) and the [roadmap](ROADMAP.md).

## Audio modes

| | Modes | Notes |
|---|---|---|
| Playback | 44.1, 48, 88.2, 96, 176.4, 192, 352.8, 384 kHz; 16, 24 (3-byte) or 32 bits; stereo | Chosen by the host, switches without a reconnect. The DAC gets 24 bits (it is a 20-bit DAC); 32-bit input keeps its top 24 bits. Above 48 kHz the codec skips interpolation stages, as the stock firmware does |
| Recording | 48 kHz, 16 bits, mono | The one microphone on the cable. No other rates: none are needed |
| Volume, transparency | every playback rate | |
| EQ presets | up to 192 kHz | Bypassed at 352.8 and 384 kHz: with the microphone open it overloaded the processor |
| Noise reduction of the recording | spectral suppression (default), level gate or off | While playback runs at 352.8 or 384 kHz with the microphone open, the gate stands in for the spectral suppression: the USB interrupt then takes up to three quarters of the core |

All playback modes were checked on T1 by counters (no underruns, also with
recording at the same time), not yet by ear. Whether anything above 20 kHz
reaches the earphones (the analog bandwidth) is not known.

## Quick start

Linux x86-64. Tools: Git, Python 3, CMake 3.22+, Ninja, Clang, ARM GCC with
newlib; the full list is in [CONTRIBUTING.md](CONTRIBUTING.md). `flash.py`
needs only the Python standard library.

### 1. Build

```
git clone --recursive https://github.com/PinusThunbergii/koza
cd koza
cmake -B build && cmake --build build
```

This gives `build/koza_flash.bin` (the image for flash), `build/switch.bin`
(the small start code, written once) and `build/koza_ram.bin` (the same
firmware run from RAM, used for installing and for trials).

To check everything that runs without a headset (formatting, host tests,
clang-tidy, the firmware on an emulated Cortex-M4), run `./tools/check.sh`.
CI runs the same command.

### 2. Access to the device

The tools talk to T1 through hidraw and USB device nodes. Allow it for your
user once:

```
sudo cp tools/70-koza.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger
```

Then reconnect T1.

### 3. First install

T1 runs the stock firmware (`lsusb` shows `be57:0238`).

```
python3 tools/flash.py ram           # optional trial: Koza from RAM, nothing written
python3 tools/flash.py install --yes
```

`install` asks the stock firmware to restart into the chip's download
loader, starts `koza_ram` from RAM, writes the switch, the image and the
slot B marker, reads each back, and restarts T1. Koza then appears as
`cafe:4b5c`, Koza Duplex.

What `install` changes, and how to go back:

- The second stock copy (firmware B at 0x2e000) is overwritten by the switch.
  Firmware A stays and remains the fallback. If you want the second copy,
  make a flash dump before the first install.
- Stock without Koza: hold the T1 key while plugging in, or run
  `python3 tools/flash.py boot-stock --yes`. The second one makes stock start
  at every power-up again; Koza stays in flash, unused, until the next
  `install`.

### 4. Updates

With Koza running from flash:

```
git pull && cmake --build build
python3 tools/flash.py status        # what runs, both image slots, the switch
python3 tools/flash.py update --yes
```

`update` writes the new image into the image slot that does not hold the
newest one, header last, and restarts T1. If the new image is broken or the
write breaks off, the previous image starts. The switch and the marker are
not touched; `install` is needed again only to repair them.

Settings and the keys from the host: `python3 tools/koza_ctl.py`
([docs/controls.md](docs/controls.md)). Details of flashing and the flash
layout: [docs/flashing.md](docs/flashing.md).

## Working in the repository

- [Architecture](ARCHITECTURE.md), [setup and rules](CONTRIBUTING.md),
  [decisions](docs/adr/).
- [How audio travels from USB to the drivers](docs/playback-path.md).
- [Run journal](docs/journal/README.md): chronological T1 and simulator
  runs. The tags `lab-2026-12-18`, `lab-2026-12-22` and
  `lab-images-2026-12-22` hold every probe and lab image used in those runs.
