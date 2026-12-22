# Koza

Reading the code for the first time: [docs/code-tour.md](docs/code-tour.md) (route, entry point, memory map).

Koza is an independent USB audio firmware for BES3005 devices. The first target is the KZ Acoustics T1 headset.

Builds work without the BES SDK or access to private research materials.

See the [project roadmap (in Russian)](ROADMAP.md) for milestones and acceptance criteria, and [how audio travels from USB to the headphone drivers](docs/playback-path.md) for the playback diagrams in Russian.

## Status

Koza runs on T1 as a USB headset: 48 kHz 16-bit stereo playback and mono capture, the codec sidetone (transparency, four levels), the T1 key and the in-line key with media gestures, EQ presets, a mains hum filter, noise reduction (a level gate, or spectral suppression by default), and settings kept in flash. It starts from flash at power-up through a switch in slot B; the stock firmware stays in slot A and starts when the key is held at power-up or when Koza fails ([docs/standalone-boot.md](docs/standalone-boot.md)). The same images also run from RAM through the bench. See [what the firmware does](docs/firmware.md) and [what is known about the hardware](docs/hardware.md).

## Working in the repository

- `./tools/check.sh` builds and tests everything that runs without a headset: host tests with sanitizers, the ARM images, the TinyUSB port and the firmware on an emulated Cortex-M4. CI runs the same command. `--core` limits it to the host tests and the ARM build.
- [Architecture](ARCHITECTURE.md), [setup](CONTRIBUTING.md), [decisions](docs/adr/).
- [Run journal](docs/journal/README.md): chronological T1 and simulator runs. The tags `lab-2026-12-18` and `lab-2026-12-22` hold every probe and lab image used in those runs.
