# T1 analog output preparation

**Status on 2026-12-16** — the user detached both transducers for the
AUDIO-10 digital tests. The probes issued no amplifier power commands. There is no
verified PMU sequence, physical mute test or measured output voltage.
This procedure starts with the stock device on a bench. It does not
authorize an analog start from the digital bridge.

## Calibration integrity

Evidence comes from bes3005-spec v0.20.0 AUDIO-09. Two reads from one
T1 matched its earlier archive. The observed record is 40 bytes at
offset 0x7d000 in a 512 KiB archive. Its version is 3. The CRC covers
bytes 8 through 39. The remaining calibration fields are opaque.

Build with `./tools/check.sh`. Run the offline checker on an existing
local copy belonging to the same unit. It accepts either a record or a
complete 512 KiB archive. Do not commit either file.

```sh
build/host/calibration_check /path/to/local-copy.bin
```

Exit code 0 means the envelope and CRC match. Code 1 rejects the
header, version or CRC. Code 2 indicates a usage, size or read error.
The [board validator](../../boards/kz-t1/calibration.c) has no hardware
access. It is compiled for Cortex-M4 separately from the USB images.
The check cannot identify an individual T1 or judge the coefficients.
Preserve the original sector. Stop on mismatch. Never auto-repair,
substitute another unit's data or run calibration as a fallback.

## Evidence needed before an analog test

| Item | Evidence so far | Next observation |
|---|---|---|
| Digital gain | AUDIO-10 confirmed independent readback of 0x90 and 0x94 with the interface off, and 0x98 toggled at zero settings | Confirm the active gain and latch separately |
| Physical mute | No electrical evidence | Compare a known reference signal with mute asserted and released on the same dummy load |
| Power and bias | AUDIO-10 observed TX drain twice at zero settings with 0x8c at 0x150207 | Identify output topology and rails, measure supply current, bias and settling at each transition |
| Calibration | Record integrity only | Verify field meanings, units, bounds and how each channel uses them |
| Failure handling | Digital RAM runs returned to stock audio | Measure mute, stream stop, loss of USB and reset on the bench before connecting transducers |

## Bench sequence

1. Disconnect transducers. Identify the return conductor for each channel
   and whether either terminal is actively driven. Select a resistive
   load and power rating from verified output specifications. Record
   resistance, rating, wiring, device revision and supply conditions.
   Unknown wiring or load is a stop condition.
2. Use appropriately rated differential or isolated measurements across
   each load. Do not connect an earth-referenced ground clip to an unknown
   output leg or remove protective earth. See the
   [Tektronix floating measurement guide](https://www.tek.com/en/documents/technical-brief/floating-oscilloscope-measurements-and-operator-protection).
3. Record the scope model, differential probe ratio, DC coupling, range,
   sample interval, bandwidth and zero-input noise. Set voltage, current
   and thermal stop limits from the verified bench and device ratings
   before power-up. Reject clipped or incomplete traces.
4. Capture stock idle, start with silence, steady state, stop and return
   to idle. Repeat for both channels. Save raw traces and timing markers.
   Check differential DC, excursions and supply current. A silent source
   alone cannot distinguish a working mute from an inactive source.
5. Keep Koza analog enable pending until the reference, calibration
   semantics, power sequencing and independent mute are reviewed.
   The first powered Koza experiment should retain the dummy load
   through shutdown and reset. Verify the shutdown path before any
   listening test.

## Analyze a capture offline

Export simultaneous differential voltages in volts and time in seconds
with the exact CSV header `time_s,left_v,right_v`. Supply four increasing
times from the trace markers. The example uses illustrative times only.

```sh
python3 tools/output_trace.py trace.csv --cuts 0.1 0.3 1.0 1.2 > summary.json
```

Each boundary belongs to the new window. The five windows are before,
startup, steady, shutdown and after. Each must have at least two samples.
The tool reports sample means, extrema, peak-to-peak voltage and the
signed largest absolute sample with its time. It reports the smallest
and largest sample interval. Inspect gaps and verify uniform sampling
before interpreting the steady mean as DC. Peaks between samples can
be missed. There are no built-in voltage acceptance limits. Only
synthetic traces have been tested so far.

### Check capture quality

Use the instrument configuration to choose these optional checks. The
numbers below describe a synthetic example. They are not T1 ratings.

```sh
python3 tools/output_trace.py trace.csv --cuts 0.1 0.3 1.0 1.2 \
  --max-gap-s 0.000012 --rails-v 2.5 2.5 --require-variation > summary.json
```

- `--max-gap-s` rejects intervals longer than the supplied time, including
  across window boundaries. Allow for timestamp rounding. This example
  allows 12 microseconds for an expected 10 microsecond interval.
- `--rails-v` gives the positive absolute measurement range in volts for
  left and right, respectively, for symmetric ranges centered at zero.
  Reaching either polarity of a limit rejects the trace. An upstream stage
  can still clip below the configured limit.
- `--require-variation` rejects a channel with one identical value throughout
  the file. Use it when a change is expected. A constant section such as a
  silent startup is allowed. Noise alone can satisfy this check.

The JSON records the chosen options under `checks`. Each channel retains
its raw `mean_v`. Its `mean_change_v` subtracts the same channel's mean
in the before window. Review both values because subtraction can hide
an offset that was present at the start. A rejected capture exits with
code 2 and no JSON. Passing these checks gives no electrical approval.

## Simulated stereo playback

The optional [ARM bridge test](usb.md#offline-arm-test-of-the-digital-tx-bridge)
also has an audio variant. From the repository root with the same environment run

```sh
build/bridge-venv/bin/python sim/audio.py
```

The [test adapter](../../sim/bridge_audio.c) replaces silence at the PCM
queue input using linker wrappers in a temporary ARM ELF. The USB packet
gate still receives only zeros. After rendering, the adapter calls the
[DAC controller](../../core/dac.c) and the [digital gain stage](../../core/output.c).
The model reads both alternating buffers in DMA consumption order, checks
each sample against a sine reference and exports the actual buffer bytes to
`build/koza-stereo.wav`. It never opens a sound device.

| Second | Left | Right |
|---|---|---|
| First | 1 kHz | Silent |
| Second | Silent | 2 kHz |
| Third | 1 kHz | 2 kHz |

Each second contains 200 ms of silence, 20 ms of attack, 560 ms
at constant level, 20 ms of release and 200 ms of silence. The target
gain is 256/32768. The observed peak is 255 PCM16 counts, about −42.2 dBFS.
The model checks 144000 stereo frames at 48 kHz. Digital level does not
predict sound pressure or switching transients.

The controller starts at zero. One owner supplies approval, mute
confirmation, stable playback of silence and unmute confirmation in
order. A normal stop fades to zero, then waits for the adapter to confirm
drain, mute and power down. Unexpected events, invalid active gain and
incomplete blocks latch an emergency request. The next render produces
zero samples. The caller owns deadlines, must report timeouts as
`DAC_FAILURE` and must handle any samples already queued in DMA or the FIFO.
A new session requires fresh state.

All acknowledgements in this test are synthetic. The board adapter for
power, calibration, physical mute, fault handling and feedback remains
unimplemented. The fixture timings are test inputs. The production of
a WAV file does not validate output on a T1. The USB bridge image continues
to reject nonzero PCM and has no link to this adapter.

## T1 RAM benchmark of the stereo renderer

On 2026-12-16 one KZ T1 ran the [returning CPU test](../../platform/bes3005/output_probe.c)
once from RAM. The Cortex-M4 computed all 144000 stereo frames from the
same test source as the virtual bridge. The confirmations of mute, power
and drain were synthetic. The probe reads TIMER0 and writes RAM. It never
feeds the FIFO, drives DMA or enables the physical DAC.

Run `./tools/check.sh` and `build/bridge-venv/bin/python sim/audio.py`
before `build/bridge-venv/bin/python sim/output_probe.py`. The last command
executes the exact benchmark bytes in Unicorn with a fixed timer and
compares three cumulative CRC-32 values against the WAV sample bytes
excluding its header. Timer measurements come from the T1 only.

| Rendered frames | PCM bytes | Cumulative CRC-32 on T1 and in simulation |
|---:|---:|---|
| 48000 | 192000 | 0x3ee7c5a9 |
| 96000 | 384000 | 0x48b693d4 |
| 144000 | 576000 | 0x08bf76fa |

The measured sum for 3000 blocks was 6235 TIMER0 ticks. The largest
single observation was 3 ticks. At the [loader rate](bring-up.md)
of approximately 15985 Hz these correspond to about 130 microseconds
per block on average and 188 microseconds for the largest observation.
Timing includes source synthesis, eight six-frame writes, PCM dequeue
and digital gain. The entire run including CRC took 18819 ticks.
Each block represents one millisecond of audio. The test ran as fast as
possible without USB scheduling or peripheral contention. It does not
measure available time under a live stream. The final queue was empty
with no dropped or inserted frames.

The fixture confirmed the initial digital register values before and
after the call and observed the return to high-speed USB audio with
ALSA playback and capture. The tested 2188-byte `output_probe.bin`
has SHA-256 `7a19647590b649a572e3928ffd0126a24340ce863fe824daa803e775666b29b1`.
It requires the returning lab fixture, a caller stack, a fresh image
with zeroed state at 0x20006000 and 32 bytes of report storage at
0x20007800. It has no reset vector. Never flash this binary.

## Muted diagnostic session

The [muted session](../../core/muted.c) is a one-shot diagnostic for a board
adapter. It has no transition to unmute or play. It uses its own zeroed
output state and leaves the normal playback controller unchanged.

1. Start with a zeroed session and a fresh PCM queue. Supply exactly 48
   stereo frames. A short or oversized queue, a recorded drop or previously
   inserted silence aborts preparation.
2. Call `muted_prepare`. It consumes the block through the PCM renderer,
   applies zero gain and checks every sample. Only `MUTED_POWER_UP` allows
   the adapter to begin its power sequence while keeping the output closed.
3. When the board checks succeed, report `MUTED_POWER_READY`. The returned
   `MUTED_SEND_ZERO` permits a zero-only FIFO check. The adapter controls
   how many words it can safely queue. Keep nonzero PCM out of the FIFO.
4. Stop digital transmission and confirm drain before reporting
   `MUTED_TX_DRAINED`. The next request is `MUTED_POWER_DOWN`. Report
   `MUTED_POWER_OFF` only after the adapter has checked shutdown.

The adapter owns timeouts and hardware cleanup. An invalid event, a changed
sample or `MUTED_FAILURE` clears the block and latches `MUTED_ABORT`.
On abort the adapter must still stop TX and unwind any power steps already
started. Zero samples do not establish physical mute.

Run `./tools/check.sh` to build for host and Cortex-M4 and run the
[host tests](../../tests/muted_test.c). This controller is independent of
the USB bridge and does not change the normal playback path. The public
build contains no T1 power commands.

## Diagnostic tone in software

[The tone source](../../core/tone.c) generates 440 Hz PCM16 at 48 kHz in one
selected channel. The other channel stays zero. A 1,200-frame phase period
contains 11 cycles. The quarter-wave table needs 602 bytes, with no floating
point or allocation in the render path. The target is 128/32768 (about
−48.2 dBFS). Integer scaling gives a measured digital peak of 127 counts.
This level makes no prediction about output voltage or acoustic level.

Use a fresh zeroed session for each channel. Keep the channel fixed.
The simulated owner drives the [DAC state machine](../../core/dac.c) to
DAC_PLAY before the first render. It consumes 500 blocks of 48 frames,
including 20 ms attack and 20 ms release. Submit the final block before
acting on DAC_DRAIN. After drain, the owner must confirm mute and shutdown.
The duration is counted in frames. A stalled transport still needs a timeout
and an independent hardware shutdown path. A rejected render clears the
supplied block and requests DAC_EMERGENCY. It cannot retract queued frames.

[Host tests](../../tests/tone_test.c) compare every frame with a double-precision
sine and inject failure before each block. Run ./tools/check.sh for host tests,
ARM compilation and existing Renode regressions. The tone source has no board
adapter and is absent from the muted diagnostic image.

## Local tone through the simulated DMA ring

Run `python3 -B sim/tone_dma.py` from the repository root with ARM GCC,
binutils and Unicorn 2.1.4. The temporary Cortex-M4 build uses
`KOZA_SIM_TONE`. It has a local source, synthetic DAC acknowledgements
and no USB packet entry point. The standard bridge keeps its silence
check. The simulator never enables the analog channels.

Each channel runs separately with two alternating PCM buffers and four
linked DMA descriptors. The source makes 500 blocks available without
waiting for USB. The report field normally used for received packets
holds the DAC request in this build. Each handoff transfers 96 halfwords
in interleaved PCM16 order. The model compares the active buffer at
acquisition and completion, keeps the last four halfwords queued across
block boundaries and drains them individually after the final completion.
The DAC must remain in DRAIN until the queue is empty. Each captured
96,000-byte stream is compared with a native render by SHA-256 and checked
against an independent sine reference.

The fault cases cover channel selection, cancellation, DMA error, missed
completion, descriptor link, source address, empty and excessive FIFO
counts, stalled drain and a wrong final source address. The harness checks
emergency state, cleanup and rejection of a restart in the same session.

The model advances the timer by 16 ticks per block and consumes data at
a prescribed rate. It cannot establish physical channel order, actual
sample rate, CPU deadlines, transient writes between snapshots or analog
output behavior. A DMA completion alone does not prove an empty FIFO.
