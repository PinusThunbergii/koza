# Koza — roadmap

[About](README.md) · [From USB to the headphones](docs/playback-path.md) · Plan as of December 17, 2026

**Koza 0.1** — the KZ T1 works as a USB headset on its own firmware from RAM without the BES SDK. The first profile uses PCM 48 kHz, 16-bit, stereo playback and mono recording. The stock flash stays unchanged.

**Koza 1.0** — the headset starts on its own after it is plugged in and supports audio processing, configuration through an app, updates and recovery.

## Order of work

Stage numbers group tasks. The current order of work for the T1 is as follows.

1. Check [playback continuity](docs/usb.md#frame-continuity) on Linux. For 30 minutes, every stereo frame must arrive over USB and pass through the DMA buffer once, in the original order.
2. Finish the microphone check. Linux received live audio over USB IN. In a separate one-minute diagnostic, rate matching removed queue underruns after start. [A one-minute duplex with music and speech](docs/usb.md#one-minute-full-duplex-at-48-khz) passed on the T1. Recording quality and longer sessions remain to be checked.
3. Check the stability of simultaneous playback and recording, reopening, pauses and rate changes. First 48 kHz, then 44.1 kHz. A 44.1 kHz duplex with the output closed is verified on the T1. In one T1 image, both hardware resamplers handled the 44.1 → 48 → 44.1 kHz selection over USB with the output closed.
4. Add local transparency with a level limit and measure the latency.
5. Move on to configuration, profile storage and the app. The existing bench commands and telemetry remain development tools.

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
- [x] Check [the 44.1 kHz digital loopback](docs/usb.md#digital-loopback-at-441-khz) on the T1 with packets of 44 and 45 frames and reopening in ALSA.

**Done when** the computer recognizes Koza as a USB headset, receives a test signal and sends audio data without the physical codec involved.

## Stage 3. Audio path

- [x] Capture [the initial state of the CMU, DMA and digital codec](docs/codec.md) in the T1 download loader.
- [x] Check a hardware copy of 192 bytes between SRAM buffers on DMA channel 0 with bounds checking.
- [x] Check [a two-buffer DMA ring in SRAM](docs/codec.md#linked-dma-and-digital-fifo), stopping at B and data integrity.
- [x] Check TX request 1 and a finite transfer of three zero words from two DMA blocks into the digital FIFO.
- [x] Measure [TX thresholds and DMA resumption](docs/codec.md#tx-request-thresholds) after a FIFO reset on 256 zero words.
- [x] Measure [continuous FIFO drain without resets](docs/codec.md#continuous-digital-tx) on digital silence relative to TIMER0 and USB.
- [x] Check [hardware TX rate tracking at 44.1 and 48 kHz](docs/codec.md#hardware-tx-rate-tracking-at-441-and-48-khz) relative to USB every 50 ms over a one-second window of digital silence.
- [x] Check [changing the RX step without stopping DMA](docs/codec.md#hardware-rx-rate-control) on the T1 digital input and a separate hardware tracking mode in the model.
- [x] Check [duplex with hardware RX tracking](docs/codec.md#hardware-rx-rate-control) on the T1 with the output closed. After the queue filled, 7919 packets without dropouts.
- [x] Check [hardware TX and RX together](docs/codec.md#hardware-duplex-at-48-khz) on the T1 with the output closed. Over one minute, 1450 PCM blocks were checked without dropouts after start.
- [x] Detect missed completions when polling of a finite DMA chain is delayed.
- [x] Send silence from two alternating PCM16 buffers and handle a missing synthetic packet.
- [ ] Set the clock source, check RX, channel order and PCM significant bits on distinguishable data.
- [x] Pass [3000 real USB OUT packets](docs/usb.md#usb-out-to-digital-tx) through PCM and DMA into the digital FIFO with the analog channels off. Three runs of three seconds each, all 374 corrections in each.
- [x] [Check 30 minutes of digital playback on the T1](docs/usb.md#frame-continuity) through PipeWire without a monitor. All 86,400,000 frames passed both checks.
- [ ] Repeat with the PipeWire monitor and localize the earlier 1024-frame jumps.
- [ ] Check long-term rate matching, stream stop and restart with the analog output off.
- [x] Check [the live T1 microphone over USB IN](docs/usb.md#t1-microphone-to-linux-on-17-december-2026) on Linux at 48 kHz, mono PCM16.
- [x] Compare [two minutes of input diagnostics](docs/usb.md#one-minute-diagnostic-comparison-on-t1), one each with a fixed and a variable step. The number of empty packets after start dropped from 1418 to zero.
- [x] Check [simultaneous digital DMA receive and transmit](docs/codec.md#concurrent-digital-dma-on-t1) on the T1 with the output closed.
- [x] Check [both USB directions together with two DMA channels](docs/usb.md#concurrent-usb-and-codec-dma-on-t1) on the T1 with the output closed.
- [x] Check [the order of 3840 USB OUT stereo frames in two TX buffers](docs/usb.md#buffered-stereo-out-with-microphone-capture-on-t1) with the microphone active and the output closed.
- [x] Check [continuous refill of four TX buffers](docs/usb.md#repeated-tx-refill-with-microphone-capture-on-t1) with the microphone active over 50 blocks at a fixed ratio of 125/128.
- [x] Check [a one-minute duplex with TX tracking](docs/usb.md#one-minute-with-adaptive-tx-on-t1) with the output closed. The minimum calculated margin before overwrite was 1354 frames.
- [x] Check [receiving microphone PCM on Linux while sending a stereo stream](docs/usb.md#microphone-pcm-during-stereo-usb-out-on-t1) with the analog output closed.
- [x] Check [a stereo melody with the DACs and microphone active](docs/usb.md#stereo-melody-and-microphone-with-the-analog-output-closed) with the analog output closed.
- [x] Check [simultaneous melody playback and microphone PCM capture in ALSA](docs/usb.md#stereo-melody-with-live-microphone-pcm-on-t1) at 48 kHz in the audio profile.
- [x] Repeat [the duplex listening check after enabling PCM16](docs/usb.md#pcm16-listening-retest). In a short run, the earlier distortion is not audible.
- [x] Check [a one-minute duplex with live microphone and playback](docs/usb.md#one-minute-full-duplex-at-48-khz) at 48 kHz.
- [x] Compare [one-minute digital loopbacks](docs/usb.md#one-minute-digital-loopback-comparison) at 44.1 and 48 kHz on the T1.
- [x] Check [100 seconds of duplex each at 44.1 and 48 kHz](docs/codec.md#100-second-duplex-tests-on-t1) with ADC and DAC tracking, the output closed and counters on USB IN.
- [ ] Check a longer duplex with pauses and codec restart at 48 kHz.
- [x] Check [independent 44.1 kHz streams](docs/usb.md#independent-pcm-streams-at-441-khz) in the TinyUSB model and rate tracking on the host.
- [x] Match USB 44.1 kHz with the ADC and DAC on the T1 with the output closed. 150 PCM blocks were checked.
- [x] Check [44.1 → 48 → 44.1 kHz without a reboot](docs/usb.md#usb-clock-switching-on-t1) in the T1 digital loopback.
- [x] Check [how 44.1 kHz sounds and TX and RX step changes](docs/codec.md#t1-listening-and-rate-changes) on the T1 in separate runs.
- [x] Tie the USB rate selection to both hardware resamplers and check stream reopening.
- [x] Check USB PCM playback through the DAC with reopening at 44.1 → 48 → 44.1 kHz in one RAM load. At ×4, a very quiet noise is audible in pauses.
- [x] Compare the noise on digital silence. With the output closed, no noise is audible; with it open, it is barely audible and the same at both levels. The level is acceptable.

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
- [x] Check [mixing in the microphone with a level limit](docs/codec.md#local-monitor-prototype) on synthetic data.
- [x] Check [transparency scheduling at 48 kHz](docs/codec.md#monitor-scheduling-at-48-khz) in the model with a pulse and loss of sync.
- [x] Connect the [local mixer to DMA on T1](docs/codec.md#closed-local-monitor-on-t1) and check 120 blocks with the output closed.
- [x] Check [eight seconds of local mixing](docs/codec.md#reusing-buffers-over-eight-seconds) on T1 with buffer reuse and the output closed.
- [x] Check on T1 [a delayed 48 kHz echo at three levels](docs/codec.md#comparing-three-replay-levels) without sending voice over USB.
- [x] Check [level computation over 1 ms blocks on T1](docs/codec.md#closed-output-monitor-level-trials-on-t1) with the output closed and zero TX.
- [x] Check [live transparency on T1](docs/codec.md#microphone-at-normal-cable-distance) with the microphone on the cable. At normal distance the volume is not yet sufficient.
- [x] Compare [two transparency profiles](docs/codec.md#faster-response-to-quiet-speech) on a quiet signal and check the stop on a missed block in simulation.
- [x] Check on T1 the time margin with a two-block offset. Fast completed the run; latency and jitter are audible, the volume is not sufficient.
- [x] Check [keeping 20 bits and gain changes on a quiet and a strong tone](docs/codec.md#preserving-weak-signals-through-the-live-monitor) in the model.
- [x] Check in the model [24-sample blocks](docs/codec.md#half-millisecond-monitor-blocks), the 1 ms offset, the stop on lateness and the guard durations.
- [x] Compare [41 frequencies and 900 Smooth sessions each](docs/codec.md#frequency-sweep-and-repeated-monitor-trials) at both block sizes on synthetic input.
- [x] Check [the start of a quiet signal and the effect of the four lowest ADC bits](docs/codec.md#dependence-on-the-four-lowest-adc-bits) in the model.
- [x] Measure the DMA time margin on T1 with 24-sample blocks and zero TX. In the closed comparison at least 26 of 48 words remained after publishing.
- [x] Compare [two tone detectors on the same signal](docs/codec.md#distinguishing-a-single-tone-from-several-harmonics) with the output closed on T1. Longest runs 37 and 0 ms at a 24 ms threshold.
- [x] Check [the detector on noisy and moving tones](docs/codec.md#noisy-and-moving-tones) in the model. Variant 24 of 28 passed 2688 cases.
- [x] Check live Smooth Half with the new detector on T1. Both runs completed; hiss and latency are audible.
- [x] Compare [the background level after a sound](docs/codec.md#background-after-a-quiet-sound) on synthetic input.
- [ ] Check on T1 the hiss during speech and in pauses, the intelligibility of word endings and the volume with the microphone in its normal position.
- [x] Check [latency estimation from a short marker](docs/codec.md#estimating-the-codec-and-acoustic-path) on synthetic signals with noise and reflections.
- [ ] Measure end-to-end transparency latency. Target: up to 5 ms.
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
