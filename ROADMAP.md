# Koza — roadmap

[About](README.md) · Plan as of December 16, 2026

**Koza 0.1** — the KZ T1 works as a USB headset on its own firmware from RAM without the BES SDK. The first profile uses PCM 48 kHz, 16-bit, stereo playback and mono recording. The stock flash stays unchanged.

**Koza 1.0** — the headset starts on its own after it is plugged in and supports audio processing, configuration through an app, updates and recovery.

## Order of work

Stage numbers group tasks. Once the base platform runs, USB and the codec can be developed in parallel. For DSP, the protocol and the app, it is enough to agree on interfaces and prepare test data on the host.

```mermaid
flowchart TD
    A["0. Project foundation"] --> B["1. BES3005 bring-up"]
    A --> D["4. Audio processing on the host"]
    A --> E["5. Protocol and CLI"]
    B --> C["2. USB"]
    B --> F["3. Codec and DMA"]
    C --> G["Koza 0.1 — headset in RAM"]
    F --> G
    G --> H["Feature integration"]
    D --> H
    E --> H
    H --> I["6. Installation and updates"]
    H --> J["7. App and release preparation"]
    I --> K["Koza 1.0"]
    J --> K
```

**The critical path** goes through bring-up of the USB PHY and the analog part of the codec. Already in stage 0, collect public information on these blocks, list the gaps in the specifications and plan independent experiments. USB needs a synthetic stream, the codec a local stream through DMA. This way each block can be tested before they are connected.

## Stage 0. Project foundation

- [x] Separate the BES3005 SoC code, the KZ T1 board code and the application logic. Describe the working rules in AGENTS.md, the architecture and the ADR process.
- [x] Set up C17, minimal ASM, ARM GCC, CMake and Ninja. Start with static memory allocation and an event loop without an RTOS.
- [x] Automate formatting, static analysis, native tests with sanitizers and memory bounds checks.
- [x] Prepare CI/CD that builds and keeps the ELF, the memory map and the test reports.
- [x] Install Renode, describe the Cortex-M4 and memory, run the first C program up to a checkable checkpoint.

**Done when** a single command in a clean working directory builds the project, runs the native tests and checks that the ARM ELF starts in Renode. The build does not need the private research tree.

## Stage 1. BES3005 bring-up

[Bench, results and test limits](docs/bring-up.md). In the download loader, TIMER0 (about 15,985 Hz) and the core clock (about 80 MHz) were measured. The clock in audio mode is still unknown. On the KZ T1, the EQ key on GPIO4 is confirmed active low. Active high was visually confirmed for blue (GPIO1), green (GPIO2) and red (GPIO3). The same image took 320 SysTick interrupts in Renode and on the T1.

- [x] Record the chip specification version, the origin of the hardware facts and the open questions.
- [x] Prepare the startup code, the linker script and the vector table.
- [x] Check return from RAM with its own stack, a temporary vector table and SysTick interrupts. Compare the period with TIMER0.
- [ ] Pin down the available RAM ranges and clock stability.
- [x] Check delivery of external IRQ9 from GPIO4 on the T1 when the input configuration changes.
- [x] Check manual EQ presses via IRQ9. Four interrupts gave three accepted presses.
- [x] Check exit from WFI on IRQ9 between SysTick ticks when the GPIO4 level changes on the T1.
- [x] Confirm exit from WFI on a manual EQ press.
- [ ] Measure power consumption in WFI mode.
- [x] Check the EQ key line and polarity on the board and match it with Renode.
- [x] Turn on GPIO1–3 one at a time from RAM and compare all six readings over two passes.
- [x] Implement a hardware GPIO driver in Koza and check RGB control on the board. From RAM, 5 of 5 EQ presses were registered, polled via TIMER0.
- [x] Add basic diagnostics and event tracing.
- [x] Run our own program from RAM on the device. On Dec 16, 2026, the same 80-byte function returned `0x597B0C39` in Renode and on the KZ T1.

**Done when** the same test image reaches the checkpoint in the simulation and on the KZ T1. Differences in initial state and model limits are recorded.

## Stage 2. USB

- [x] Determine from registers the DWC2 configuration, the number and directions of endpoints, the FIFO size and DMA capabilities.
- [x] Build [TinyUSB for Cortex-M4](docs/usb.md) without the SDK, check the FIFO allocation and two EP0 cycles with HID on the host.
- [ ] Implement USB PHY initialization and a TinyUSB port for the BES3005.
- [x] Check [Koza RAM detection and reconnection](docs/usb.md) on Linux. Two starts from the download loader, Full Speed, EP0 only.
- [ ] Check a repeated USB reset without restarting Koza.
- [x] Check [exchange over EP0](docs/usb.md) on the T1. The host sets a marker and reads the EQ state and the press counter.
- [ ] Add HID for the media key and a service configuration channel.
- [x] Test the [PCM16 buffers](docs/pcm.md) on the host, including variable packet length, overflow, underrun and rate mismatch.
- [x] Check [UAC2 from Koza to the host](docs/usb.md#koza-tone) on the T1. Synthetic mono signal at 48 kHz, PCM16 and reopening in ALSA.
- [x] Check [a PCM16 stereo stream from the host with simultaneous mono return](docs/usb.md#koza-duplex). On the T1, three checks of 48,000 frames each passed, including reopening both streams.

**Done when** the computer recognizes Koza as a USB headset, receives a test signal and sends audio data without the physical codec involved.

## Stage 3. Audio path

- [x] Capture [the initial state of the CMU, DMA and digital codec](docs/codec.md) in the T1 download loader.
- [x] Check a hardware copy of 192 bytes between SRAM buffers on DMA channel 0 with bounds checking.
- [x] Check [a two-buffer DMA ring in SRAM](docs/codec.md#linked-dma-and-digital-fifo), stopping at B and data integrity.
- [x] Check TX request 1 and a finite transfer of three zero words from two DMA blocks into the digital FIFO.
- [x] Measure [TX thresholds and DMA resumption](docs/codec.md#tx-request-thresholds) after a FIFO reset on 256 zero words.
- [x] Measure [continuous FIFO drain without resets](docs/codec.md#continuous-digital-tx) on digital silence relative to TIMER0 and USB.
- [x] Check drain rate adjustment from USB over a one-second window with feedback every 50 ms.
- [x] Detect missed completions when polling of a finite DMA chain is delayed.
- [x] Send silence from two alternating PCM16 buffers and handle a missing synthetic packet.
- [ ] Set the clock source, check RX, channel order and PCM significant bits on distinguishable data.
- [x] Pass [3000 real USB OUT packets](docs/usb.md#usb-out-to-digital-tx) through PCM and DMA into the digital FIFO with the analog channels off. Three runs of three seconds each, all 374 corrections in each.
- [ ] Check long-term rate matching, stream stop and restart with the analog output off.

- [x] Check [the T1 calibration format and CRC](docs/output.md) against the archive and two reads. Prepare the oscilloscope trace analysis.
- [ ] On a dummy load, measure the normal output, offset, mute and transients at start and stop.
- [ ] Check the power-up sequence of the PMU, analog supply, codec and calibration.
- [ ] Set up DMA, ADC and DAC. First check silence, offset and transients on a dummy load.
- [ ] Check local playback and recording, hardware volume and mute.
- [ ] Connect the codec to USB, align the clocks and track buffer fill.

**Koza 0.1 acceptance.** On Linux and a Pixel 7a, run 30 minutes each of simultaneous playback and recording in the first profile. Check that there are no dropouts and no steady drift in buffer fill. Save the build ID, the conditions and the measurement results.

## Stage 4. Audio processing

- [ ] Build a float32 path and a bench for processing WAV files on Linux.
- [ ] Implement parametric EQ, preamp, gain control, a limiter and a host-independent output limit.
- [ ] Start with five EQ bands. Evaluate ten bands and separate per-channel tuning against the measured load.
- [ ] Add local transparency and measure the end-to-end latency. The target is up to 5 ms.
- [ ] Implement noise suppression in the speech recording branch.
- [ ] Separately study ANC for the listener. Measure the lead time and the correlation between the mic signal and the noise at each ear. Decide on feasibility based on the results.

**Done when** the effects are verified on reference signals and on the device, preset switching fits within the block processing deadline, and the output limit holds when streams are mixed. The ANC decision is documented.

## Stage 5. Control

- [ ] Describe a versioned protocol, device capabilities and test messages.
- [ ] Implement a Linux CLI, parameter reading, temporary application and reverting of presets.
- [x] Set up [RGB and EQ gestures](docs/usb.md#rgb-control-and-eq-mapping) from Linux over USB in RAM. Single press, double press and hold were checked on the T1.
- [ ] Add media commands and actions for audio profiles. Evaluate lighting integration with the OS.
- [ ] Add telemetry, a Flight Recorder ring event log and replay of failures on the host.

**Done when** the user changes settings during playback without recompiling the firmware. Persistent storage comes in stage 6.

## Stage 6. Permanent installation

- [ ] Before writing to flash, demonstrate recovery when the app hangs before USB comes up. Keep the stock download loader, backup firmware B and the calibration.
- [ ] Check the layout and implement settings storage with recovery of the last intact copy.
- [ ] Define the package format, compatibility and integrity checks, update and rollback.
- [ ] Simulate power losses and hangs, then repeat the tests on a spare unit.
- [ ] Check standalone start from flash after a full power-off.

**Done when** the headset starts on its own, settings persist, and a failed update allows recovery without the damaged app.

## Stage 7. App and release

- [ ] Implement an Android companion with a graphic EQ, preset import and export, diagnostics and local configuration without an account.
- [ ] Hook up updates from a local package after stage 6 acceptance.
- [ ] Compare power consumption at idle, during playback, recording, transparency and USB suspend. Check resume.
- [ ] Publish a compatibility matrix for OSes and supported formats. Check capabilities up to the stock 384 kHz, and state the DSP bypass conditions separately.
- [ ] Choose an open license, check file origins and dependency terms. Prepare sources, packages, installation and recovery instructions.

**Koza 1.0 acceptance.** On the supported platforms, the full path from installation and configuration to update and rollback is verified. Device limits and test results are recorded.

## Preliminary risk assessment

| Stage | Complexity | Uncertainty |
|---|---|---|
| 0. Project foundation | Low | Low |
| 1. BES3005 bring-up | Medium | Medium |
| 2. USB | High | High |
| 3. Audio path | Very high | Very high |
| 4. Audio processing | Medium | Medium |
| 5. Control | Low | Low |
| 6. Permanent installation | High | High |
| 7. App and release | Medium | Low |

We revise the estimates after the first independent tests of the USB PHY and the codec, then after recovery is verified. No dates are set yet.
