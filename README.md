# Koza

Reading the code for the first time: [docs/code-tour.md](docs/code-tour.md) (route, entry points, memory map).

Koza is an independent USB audio firmware project for BES3005 devices. The first target is the KZ Acoustics T1 headset.

The first milestone is a RAM-resident USB headset with 48 kHz, 16-bit stereo playback and mono capture. Development starts with C17, minimal assembly, native tests and a Renode model.

This repository will contain the firmware, board support, emulator models, configuration protocol, companion app and development tools. Builds must work without the BES SDK or access to private research materials.

See the [project roadmap (in Russian)](ROADMAP.md) for milestones, dependencies and acceptance criteria.
See [how audio travels from USB to the headphone drivers](docs/playback-path.md) for the playback diagrams in Russian.

## Status

Koza runs from RAM on T1 through the factory loader. The factory flash is untouched. Confirmed on hardware: USB audio both ways at 48 and 44.1 kHz, 30 minutes of loss-free digital playback, DAC output, live microphone capture, EQ presets and button gestures. Not yet done: one firmware image built from this repository, analog output sequencing, standalone boot from flash. The codec sidetone (own voice through the codec) was heard on T1 from a bench image; it is not yet in a Koza image. See the [roadmap (Russian)](ROADMAP.md) and [what is known about the hardware](docs/hardware.md).

## Working in the repository

- `./tools/check.sh` builds and tests everything that runs without a headset: host tests with sanitizers, ARM images, Renode, the TinyUSB port and the Cortex-M4 streaming model. CI runs the same command. `--core` limits it to host, ARM and Renode.
- [Architecture](ARCHITECTURE.md), [setup](CONTRIBUTING.md), [decisions](docs/adr/).
- [Run journal](docs/journal/README.md): chronological T1 and simulator runs. Tag `lab-2026-12-18` holds every probe used in those runs.
