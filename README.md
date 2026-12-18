# Koza

Koza is an independent USB audio firmware project for BES3005 devices. The first target is the KZ Acoustics T1 headset.

The first milestone is a RAM-resident USB headset with 48 kHz, 16-bit stereo playback and mono capture. Development starts with C17, minimal assembly, native tests and a Renode model.

This repository will contain the firmware, board support, emulator models, configuration protocol, companion app and development tools. Builds must work without the BES SDK or access to private research materials.

See the [project roadmap (in Russian)](ROADMAP.md) for milestones, dependencies and acceptance criteria.
See [how audio travels from USB to the headphone drivers](docs/playback-path.md) for the playback diagrams in Russian.

## Status

Run `./tools/check.sh` to build and test the native code and Cortex-M4 simulator image. See [setup](CONTRIBUTING.md) and [architecture](ARCHITECTURE.md).

The [bring-up report](docs/bring-up.md) covers the simulated SysTick, GPIO and RAM probe. The simulator ELF files are distinct from the returning RAM calls tested on a headset. The SysTick experiment includes a temporary vector table and a separate stack. No installable headset image is available yet. The open-source license is pending selection.

See the [2026-12-16 validation report](docs/2026-12-16-validation.md) for the physical interrupt tests, long simulator runs, clock limitations and synthetic PCM results.

The [USB port experiment](docs/usb.md) builds TinyUSB separately with `./tools/check-usb.sh` and runs ten host checks without hardware. Linux configured the full-speed Koza RAM device twice on one T1 using the loader’s active PHY. The separate [Koza Tone image](docs/usb.md#koza-tone) streams synthetic UAC2 mono PCM to Linux at 48 kHz. [Koza Duplex](docs/usb.md#koza-duplex) accepts stereo PCM and returns a mono signal simultaneously. The separate [digital TX bridge](docs/usb.md#usb-out-to-digital-tx) accepts 3000 packets of silence and returns DMA counters.

The [stereo streaming simulator](docs/usb.md#stereo-streaming-on-the-cortex-m4-model) runs TinyUSB and the DMA bridge on an emulated Cortex-M4. It accepts a 48 kHz stereo WAV and checks the captured samples through gain changes and a scheduled stop.

The [EQ diagnostics](docs/usb.md#eq-diagnostics-over-ep0) support live USB polling of the T1 button from Linux. The RAM session accepts a volatile tag and reports raw and debounced levels, press count and sample time.

The [RGB and gesture controls](docs/usb.md#rgb-control-and-eq-mapping) let the Linux client assign LED actions to single taps, double taps and holds without recompiling. The assignments last for one RAM launch.

[Codec bring-up](docs/codec.md#continuous-digital-tx) now covers autonomous TX drain, USB-referenced rate tracking and two alternating PCM16 buffers on one T1. The RAM probes send zeros with the analog output channels disabled. USB OUT now reaches the digital FIFO on T1. Nonzero playback, physical capture and analog output remain open.
