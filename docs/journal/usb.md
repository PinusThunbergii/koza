# BES3005 USB device bring-up

## Reproduce

Run `./tools/check-usb.sh` on Linux with the normal [Koza toolchain](../../CONTRIBUTING.md), curl and GNU coreutils. For an offline run place the [TinyUSB 0.21.0 archive](https://codeload.github.com/hathach/tinyusb/tar.gz/refs/tags/0.21.0) at `build/tinyusb-0.21.0.tar.gz`. The script verifies SHA256 before extraction. It adds one board include branch in a temporary copy of [dwc2_common.h](https://github.com/hathach/tinyusb/blob/0.21.0/src/portable/synopsys/dwc2/dwc2_common.h). The source archive stays intact. See the [upstream license](https://github.com/hathach/tinyusb/blob/0.21.0/LICENSE).

The check builds the device core, FIFO, Audio, HID and Synopsys DWC2 drivers for Cortex-M4 with soft-float ABI, no RTOS and no BES SDK. The output is a relocatable object in `build/usb/tinyusb.o`. It has no startup or linked hardware hooks. Never send it to the headset. See `defined.txt`, `unresolved.txt` and `size.txt` in that directory. On local ARM GCC 16.2.0 with -Os the object contained 15,462 bytes of text, 29 bytes of initialized data and 1,548 bytes of BSS before final linking. These sizes exclude the application, descriptors, stack and unresolved dependencies.

## Evidence and assumptions

The USB-02 and USB-03 observations in bes3005-spec v0.12.0 identify a DWC2 controller at 0x40180000. The loader uses DMA and full speed on the FS PHY. The factory headset returns at high speed. The relocatable audio build targets high speed. The RAM experiment uses full speed. A full-speed-only connection would require a different packet plan. The loader snapshot supplies no validated cold-start procedure.

The live GDFIFOCFG encodes 1,024 words and an endpoint information boundary at 968. GHWCFG3 reports 968 words. The experiment conservatively budgets 968. With seven endpoint numbers including EP0, the pinned [DCD allocator](https://github.com/hathach/tinyusb/blob/0.21.0/src/portable/synopsys/dwc2/dcd_dwc2.c) reserves another 14 words for buffer DMA, giving a top of 954. Its computed GDFIFOCFG differs from the loader value. Verify the writable fields, endpoint metadata and minimum TX depths before changing the FIFO layout. Small allocations below are driver outputs only.

| Model allocation | Packet bytes | Start word | Words |
|---|---:|---:|---:|
| Shared RX including EP0 and stereo OUT 0x01 | 64 max, playback 28 | 0 | 62 |
| EP0 IN | 64 | 938 | 16 |
| Mono IN 0x81 | 14 | 934 | 4 |
| Feedback IN 0x82 | 4 | 933 | 1 |
| HID IN 0x83 | 8 | 931 | 2 |

The 28 and 14 byte limits allow seven frames in a 125 µs slot for the [PCM model](pcm.md). The proposed layout uses four of the five IN slots including EP0. The remaining free interval in the allocator is 869 words. This calculation does not validate physical endpoint pairing, throughput, DMA alignment or feedback behavior.

## Six host checks

1. `tests/usb/dwc2_test.c` runs the pinned driver's allocation and speed decoding against an in-memory register block. It checks measured capabilities, the loader's FS status, synthetic HS status, placement, a fifth IN slot, rejection of a sixth, an invalid endpoint number and an RX collision. It does not simulate reset completion, write-one-to-clear bits or data movement.
2. `tests/usb/control_test.c` drives the TinyUSB device stack with a mock controller. It performs two HS bus resets, short and full device descriptor reads, address assignment, configuration and HID report descriptor reads, then Play/Pause and release. The fixture has only a HID interface and zero placeholder VID/PID. No media events reach the OS. Audio is compiled but inactive in this HID test.
3. The same mock controller runs two FS cycles with the actual RAM descriptors and the vendor class. It checks the device and configuration bytes, string callback, configuration selection and absence of data endpoints.
4. `tests/usb/tone_test.c` checks the fixed EP1 allocation, UAC2 clock requests, alternate setting and 1,000 synthetic PCM packets. It simulates completions without hardware DMA.
5. The duplex version of this test runs 1,000 stereo OUT and mono IN packet pairs and rejects the old 61-word RX layout.
6. `duplex_check --self-test` exercises the Linux comparison logic in memory and rejects a duplicated packet and reversed channels.

## Warm RAM experiment

The same script links a separate `build/usb/enum.elf` and emits `enum.bin`.
The lab-only identifiers `cafe:4b5a` must be replaced before distribution.
The linker places the entry at 0x20006400 and includes zeroed state in the image.
The caller supplies an aligned stack above 0x20009800, masks external interrupts,
keeps SysTick available and guarantees reset on return, fault or timeout.
This binary requires that fixture. Never flash it or run it by itself.

`Warm init` (tag `lab-2026-12-22`) checks the live USB-03 profile,
disables global USB interrupt delivery and detaches for 4,000 TIMER0 ticks.
The FS build renames the cold initialization function in a temporary DCD copy
and skips FIFO allocation on bus reset. The standard DCD flushes FIFOs and
sets up EP0 DMA. The foreground loop polls masked status and services TinyUSB
for about 5.5 seconds including detach. No data endpoint may be opened with
this allocator bypass. The upstream flush loops and TIMER0 waits can stall.
An independent SysTick deadline limits the experiment while the CPU clock and
exceptions remain available.

### Physical T1 result on 2026-12-16

In bes3005-spec v0.13.0 USB-04, Linux selected configuration 1 twice in
separate loader sessions through the same hub. It read the expected 36 bytes
of device and configuration descriptors, product Koza RAM and speed 12 Mbit/s.
The first observations came at 533 and 540 ms. The factory device returned
at 480 Mbit/s with both ALSA nodes after 6.056 and 6.160 seconds.
The bench image was 8,688 bytes with SHA-256
`3ad5c8a13e190e5f05e947c53677c06caf8f288dac9221c8486b96daa6e925b9`.
A separate timer-only control recovered after 8.524 seconds.

Next verify a second physical bus reset in one session.
Cold PHY startup, VBUS changes, IRQ routing, high speed
and analog playback remain open.

## EQ diagnostics over EP0

The diagnostic build uses the same warm entry and lab identity. It polls the
active-low EQ input in the foreground after USB initialization. The RGB build uses the combined T1 pad profile for the EQ
input and three LED outputs. Normal exit clears outputs and restores the pads.
The existing 20 ms debounce filter runs independently of host polling.
A key held when sampling starts counts once after the debounce interval.

These device-recipient vendor requests require configuration 1 and index zero.
All multi-byte fields use little-endian order. Unknown commands, wrong direction,
invalid lengths and nonzero reserved fields stall EP0.

| Request | Type | Code | Value | Length |
|---|---|---|---|---|
| Set volatile tag | 0x40 | 0x51 | any 16-bit tag | 0 |
| Read EQ | 0xc0 | 0x52 | 0 | 10 |

| Byte offset | Meaning |
|---|---|
| 0 | Protocol version 1 |
| 1 | Bit 0 raw pressed, bit 1 debounced pressed, remaining bits zero |
| 2–3 | Last tag |
| 4–5 | Count of debounced presses |
| 6–9 | Approximate milliseconds from entry at the latest sample |

The tag and counter start at zero per RAM launch and survive a USB bus reset
within that launch. A tag identifies a round trip. It provides no authentication.
There are no persistent settings or firmware update commands.

On Linux, `./tools/check-usb.sh` builds `build/usb/eq_watch`. For passive monitoring, pass the current
Koza RAM usbfs node as its sole argument. The client checks descriptors, sends
a new tag every 50 reads and requests snapshots about every 20 ms. It prints
changes and periodic samples. A host can miss brief edges between polls.
Use the count to detect accepted presses during those gaps. The client stops
at 200 reads or 4,750 device milliseconds to leave time before detachment.

The optional udev rule (then `tools/70-koza-ram.rules`, now replaced by [tools/70-koza.rules](../../tools/70-koza.rules)) grants access to the
active local seat on systems with uaccess. Install it in /etc/udev/rules.d/
and reload rules before the next RAM launch. This rule only matches the
temporary Koza identity. The build never installs system files.

### Physical EQ check on 2026-12-16

The 9,160-byte RAM build on the same T1 had SHA-256
`05c976eff26140b83ff723c4cc15e6753b66c5331d047d53dfc131de5a81b7c0`.
Opening usbfs immediately at configuration could fail with EACCES even after
rule installation. The fixture waited up to 1.2 seconds for read/write access.
The two successful sessions each returned 200 valid snapshots with four
successive tags (0x4b00 through 0x4b03). The idle control recorded zero presses.
The manual run showed the following first observations in device milliseconds.

| Count | Raw down | Filtered down | Raw up | Filtered up |
|---|---|---|---|---|
| 1 | 1026 | 1047 | 1271 | 1292 |
| 2 | 2453 | 2474 | 2617 | 2638 |
| 3 | 3983 | 4004 | 4126 | 4146 |

The operator did not independently count presses. These sampled intervals
cannot establish end-to-end latency or exclude missed presses. Factory audio
and both ALSA nodes returned after 6.071 and 6.062 seconds respectively.

## RGB control and EQ mapping

The RGB build extends the same configured EP0 protocol. Index must be zero.
It accepts only one active channel at a time on the measured T1.

| Request | Type | Code | Value | Length |
|---|---|---|---|---|
| Set color | 0x40 | 0x53 | 0 off, 1 blue, 2 green, 4 red | 0 |
| Replace map | 0x40 | 0x54 | packed actions | 0 |
| Read state | 0xc0 | 0x55 | 0 | 8 |

The low three nibbles of the map select tap, double tap and hold respectively.
Bits 12–15 must be zero. Each nibble accepts a color, 5 for next (blue, green,
red, blue) or 6 to leave the current output unchanged. A bad field rejects
the entire command. The default is 0x666 with the LED off. Assignments take
effect when a gesture is recognized, including gestures already in progress.
A direct color change leaves the map intact. All state is volatile.

| Read state offset | Meaning |
|---|---|
| 0 | Version 1 |
| 1 | Commanded color |
| 2 | Sampled GPIO1–3 levels shifted right by one bit |
| 3 | Last gesture, 0 none, 1 tap, 2 double, 3 hold |
| 4–5 | Packed map, little endian |
| 6–7 | Recognized gesture count, little endian, including ignored gestures |

The [gesture detector](../../core/gesture.c) uses debounced transitions. A tap
fires 300 ms after release unless the next press starts earlier. A double
fires on the second short release. A hold fires once at 650 ms and consumes
any pending tap. Releasing a hold never triggers another action. Polling
returns the latest event and count. There is no event queue.

### Linux client

Use the current Koza RAM node for each session. For example, with the node
path in `$node`, run one of these commands during a fresh launch.

```bash
build/usb/eq_watch "$node" demo
build/usb/eq_watch "$node" off blue green red
build/usb/eq_watch "$node" blue next off ignore
```

The demo disables gesture actions and checks blue, green, red and off against
GPIO feedback. The other commands take initial color, tap, double and hold
in that order, then monitor both EQ and RGB. The client checks levels after
10 ms for direct commands. GPIO feedback alone cannot verify visible light.

### T1 validation on 2026-12-16

The 9,660-byte normal RAM image produced GPIO values 1, 2, 4 and 0 in
the direct test. With map 0x421, the physical button produced these results
across two sessions. Times are first observed debounced samples.

| Input | Device milliseconds | Event | GPIO feedback |
|---|---|---|---|
| Hold | 1095–2992 | One hold, no repeat | 4 red |
| Single | 1198–1343 | One tap | 1 blue |
| Double | 2293–2396 and 2499–2602 | One double | 2 green |

One attempted session had no device before launch. After reconnection a
window recorded no presses. For repeatable timing use
`build/usb/eq_watch "$node" red blue green red`. When red lights up,
press and release once. After blue, double click promptly. In the successful
run Linux received 200 snapshots and factory ALSA returned after 6.158 s.

The separate 9,668-byte `enum_self.bin` feeds synthetic levels to the
debouncer instead of sampling the physical key. It uses real USB and GPIO
on T1. With the same self-test binary, map 0x421 returned levels 1/2/4
and map 0x014 returned 4/1/0. Both runs counted four presses and three
gestures. Both images require the same external reset fixture.

## Koza Tone

The separate `tone image` (tag `lab-2026-12-22`) inherits the loader
PHY and uses the same bounded RAM fixture as the EP0 experiments. It has
a dedicated lab identity `cafe:4b5b`, product Koza Tone. The USB Audio 2.0
capture interface has idle alternate 0 and active alternate 1. The source
is a 1 kHz triangle, mono S16_LE at 48 kHz. It has no physical microphone,
playback, EQ, RGB or vendor interface. Never flash `build/usb/tone.bin`.

For this target the build renames TinyUSB's ISO allocator in a temporary
copy. The replacement accepts only EP1 IN with 96 bytes and the measured
32-word TX FIFO at word 94. No FIFO resizing is needed. The callback
queues 48 samples per full-speed frame. The mock observes two initial
empty transfers before the first complete period.

### Linux check

After the fixture starts Koza Tone, locate its card number in /proc/asound/cards.
Run `build/usb/tone_check N` with that number during the RAM window.
The client checks the USB ID and product before opening the hardware PCM
and again before capture. It requests one channel without resampling,
explicitly starts ALSA and checks 48,000 frames against the expected
triangle in memory. It requires a duration between 0.95 and 1.15 seconds.
No recording is saved. The normal build and CI never open a sound card.

### Physical T1 results on 2026-12-16

The original 10,436-byte binary had SHA-256
`2ff6a9bd0ec59bbf43334fa974d15078925c2838fda68a2878bf3f98cf9b78e5`.
Linux reported synchronous endpoint 0x81 at 12 Mbit/s. Initially the first
read returned EIO in PREPARED. An experimental change to DWC2 packet
counts did not resolve it. Explicit snd_pcm_start reached RUNNING with
both variants. We kept the original packet handling. The cause of the
implicit start failure remains unresolved.

| RAM launch | ALSA open | Frames | Mismatches | Seconds |
|---|---|---|---|---|
| A | First | 48000 | 0 | 1.0024 |
| B | First | 48000 | 0 | 1.0028 |
| B | Reopen | 48000 | 0 | 1.0032 |

Factory playback and capture nodes returned at 480 Mbit/s after both
launches. Identical periods cannot distinguish a missing or duplicate
whole packet. Use a sequence-bearing pattern for long continuity checks.

After extracting the shared clock callback, the Tone binary hash changed to
`8a8cf95d187b796eba232e730765e30c9bc942106b07cc3a07571ce91086249f`.
A new physical capture matched all 48,000 frames in 1.0028 seconds.

## Koza Duplex

The [full-duplex RAM experiment](../../platform/bes3005/usb/duplex.c) exposes
one UAC2 function with a fixed clock at 48 kHz. It requires the same warm
loader handoff and timed return fixture as Tone. The dedicated lab ID is
`cafe:4b5c`. Never flash `build/usb/duplex.bin`. There is no analog path.

| Host stream | Interface | Endpoint | S16_LE per 1 ms frame |
|---|---|---|---|
| Playback | 2 | 0x02 OUT | 48 stereo frames, 192 bytes |
| Capture | 1 | 0x81 IN | 48 mono frames, 96 bytes |

Alternate 0 is idle. Alternate 1 uses synchronous isochronous transfers.
The device returns (left − right) / 2, rounding toward zero after a
32-bit subtraction. Three 48-frame blocks absorb differences in callback
order. Empty reads produce silence. Short packets and writes to a full
queue are discarded. Interface changes clear queued blocks.

### FIFO layout

Only the duplex target replaces the pinned DCD FIFO setup after the flush
on reset and configuration close. The driver's RX formula gives
14 + 2 × (192 / 4 + 1) + 2 × 7 = 126 words. The layout reserves 128.
TX0, TX1 and the unused TX2 occupy words 128–160, 161–192 and 193–224.
The endpoint information boundary remains at 968. The ISO allocation
callback checks the layout and endpoint sizes before accepting either stream.

### Physical T1 check on 2026-12-16

The 11,668-byte binary had SHA-256
`e3a513eddf45c643df14be30e671e172aaa155628a5d470b90b53bfaaa15108f`.
During the fixture window run `build/usb/duplex_check N` with the Koza
Duplex ALSA card number. The client verifies identity and uses hardware
PCM without resampling. It primes playback, starts capture and playback,
then transfers 480-frame blocks over a 57,600-frame capture window.
Two distinct deterministic sample sequences follow 2,400 silent frames.
The checker locates the first 32 expected return values and compares
all 48,000 consecutive mono samples in memory.

| Launch | Open | Window in seconds | First matching frame | Mismatches |
|---|---|---|---|---|
| A | First | 1.2018 | 2544 | 0 |
| B | First | 1.2028 | 2496 | 0 |
| B | Reopen | 1.2024 | 2496 | 0 |

Both streams reached RUNNING on every open. The offsets include the
silent lead and asynchronous host start times. They cannot establish
codec latency. The factory T1 returned at 480 Mbit/s with both PCM nodes
after 6.069 and 6.146 seconds. Reopening ALSA did not exercise a USB bus
reset. This loopback did not exercise the codec.

## USB OUT to digital TX

The `bridge` (tag `lab-2026-12-22`) connects the full-speed
Koza Duplex playback endpoint to the T1 digital FIFO. It accepts one
three-second run of **silence only** per loader session. The individual
output channels stay disabled. Capture returns diagnostic words. Keep
this stream out of audio monitoring and speaker routing.

Build with `./tools/check-usb.sh`. The separate LTO image
`build/usb/bridge.bin` occupies 12476 of 13312 bytes, including alignment
and initialized state. Its tested SHA-256 is
`0f1b7a580325a7f94b123ddd34cd5dccb5fe14c469e35341288cddadf336e2a2`.
Use only the external warm RAM fixture with its independent reset deadline.
Never flash the image. During enumeration run `build/usb/bridge_check N`
with the Koza Duplex ALSA card number. The checker sends interleaved
PCM16 zeros and records mono telemetry over a 3.2-second window.
The ordinary Duplex checker sends nonzero test data and is unsuitable here.

### Data path and timing

Each 192-byte OUT packet contains 48 stereo frames. Eight six-frame
writes feed the existing PCM queue. Two packets prime alternating DMA
buffers, then the third starts the digital engine with one packet queued.
A four-descriptor ring transfers 96 halfwords per block. The foreground
loop checks the hardware source and link before and after refilling the
inactive slot. It cuts the final link after completion 2997, checks the
last source address, waits for the FIFO to drain and restores the baseline.

The initial Q2.30 factor is approximately 1.025. Every eight packets
after priming, the firmware compares cumulative removal with 96 times
the packet count since start. It corrects the factor relative to the
initial value within the range in AUDIO-07. Peak error counts halfwords.
It includes USB callback timing and sequential register reads.

An early version skipped an update when DMA completion coincided with
packet reception. One run completed all 3000 blocks but applied only
284 adjustments. The final polling loop services completion first, retries
an unstable count and fails if the next packet overtakes a pending update.

### Verification on one T1

On 2026-12-16 all three independent sessions returned 3000 accepted
packets, 3000 rendered blocks, 3000 DMA completions and 374 verified
updates. Final queue occupancy, inserted silence and dropped frames
were zero. The stock device returned at 480 Mbit/s after each session.

| Run | TIMER0 ticks | Peak error in halfwords | ALSA window in seconds |
|---|---:|---:|---:|
| 1 | 47960 | 30 | 3.2023 |
| 2 | 47959 | 26 | 3.2027 |
| 3 | 47962 | 22 | 3.2025 |

The first eleven little-endian 16-bit capture words carry the signature
0x4b5a, state, accepted packets, rendered blocks, completions, elapsed
ticks, inserted frames, dropped frames, queued frames, peak error and
updates. State 2 indicates completion. The host requires three consecutive
successful reports. The host tests exercise invalid reports, nonzero input,
short input and cancellation before DMA starts.

The counters establish digital progress. Identical zero packets cannot
reveal duplicated content, channel order or brief gaps between observations.
These runs do not establish analog playback, microphone capture, sustained
clock lock or behavior after reopening the stream.

### Offline ARM test of the digital TX bridge

`sim/bridge.py` (tag `lab-2026-12-22`) compiles the current bridge and PCM queue
for Cortex-M4 in a temporary directory. It runs the ARM functions directly
in Unicorn with synthetic DMA, FIFO and clock registers. No device or
firmware archive is needed. Use the ARM GCC and binutils from the regular
build plus a Python environment with Unicorn 2.1.4.

```sh
python3 -m venv build/bridge-venv
build/bridge-venv/bin/python -m pip install unicorn==2.1.4
build/bridge-venv/bin/python sim/bridge.py
```

This optional test is separate from the Renode suite. It calls the packet
and poll functions directly. The harness follows the descriptors written by
the compiled code and checks the selected source, destination, link and
zero PCM data on each simulated completion. It advances the downcounter by
16 ticks per block, including a wrap. The nominal run gives 3000 completions,
374 rate updates and 48000 synthetic ticks.

Ten fault cases cover cancellation, late nonzero data, a rejected packet,
a DMA error, a stalled completion, a broken link, queue starvation, an
unexpected source, excessive phase error and a missed update. Each checks
the terminal report and restoration of modeled registers. Additional cases
check the correction sign, clamping, errors of ±80 and ±81 halfwords,
cancellation during priming and a mismatched starting clock register.

The current one-shot bridge expects a poll after packet three. Injecting
four packet callbacks before the first poll leaves both queued blocks full
and DMA inactive. A fifth callback reports state 4. The current polling loop calls the
DWC2 handler once before each bridge poll. In the pinned TinyUSB 0.21.0
DMA path, that handler scans the OUT endpoint once and audio completion
is handled immediately. The four-callback sequence directly injected by
the test is outside this normal scheduling contract. Revisit that assumption
if moving to interrupt-driven USB. The model does not schedule USB interrupts,
simulate true bus timing or verify analog behavior. It uses a separate
test ELF without the USB stack or the RAM image's link-time optimization.

## Stereo streaming on the Cortex-M4 model

The simulation runs TinyUSB 0.21.0, Koza's UAC2 callbacks, the PCM queue,
digital gain and the DMA bridge together. The test controller in
`tests/usb/tone_test.c` (tag `lab-2026-12-22`) delivers reset, address,
configuration, clock queries and alternate settings to TinyUSB. It supplies
192 bytes of PCM16 stereo per millisecond to EP2 OUT and checks the status
signature on EP1 IN. `The CPU model` (tag `lab-2026-12-22`) follows the four DMA
descriptors and compares both channels of every 48-frame block with an
independent integer reference.

Only the simulation build defines KOZA_SIM_STREAM and KOZA_USB_HOST_TEST
together. The ELF has a mock controller, simulation entry points and no
device startup. Keep it off hardware. The T1 bridge image still rejects
nonzero samples and ends after 3000 packets.

### Reproduce

Run from the project root with the normal USB build dependencies.

```sh
./tools/check-usb.sh
python3 -m venv build/bridge-venv
build/bridge-venv/bin/python -m pip install unicorn==2.1.4
PYTHON=build/bridge-venv/bin/python ./tools/check-stream.sh --soak
```

CI runs the same suite without the optional 120003-packet soak. The short
suite crosses the old three-second boundary, tests all four stop positions,
and advances counters by whole ring revolutions to exercise wrap boundaries
and the 24-hour session cap. These jumps test arithmetic only.

### Capture a WAV

```sh
build/bridge-venv/bin/python sim/stream_wav.py input.wav build/capture.wav --gain-q15 16384
```

Use an uncompressed 48 kHz stereo PCM16 file of at least 25 blocks. The
destination must be new. The last partial millisecond gets zero padding.
The capture contains the actual modeled DMA slots, including a 20 ms linear
gain ramp at startup and a 20 ms fade followed by two silent blocks within
the file. Gain ranges from zero to 32768 (unity). The command above uses
half amplitude. The test WAV generated by sim/audio.py already has silent
edges, so the unity capture should match that file byte for byte.

### Session behavior

The fixture starts muted. The harness sets the target directly. USB volume
controls remain future work. A scheduled stop needs another 22 rendered
blocks from the source. Two DMA slots may already be in flight.
An abrupt alternate-setting close cancels immediately. It cannot rely on
future packets to complete a fade. A new alternate setting clears stream
counters, queued samples and gain after a clean stop or cancellation.
The test starts again without restarting the CPU and checks that a DMA
fault stays latched. Short packets, a missing refill, an invalid gain and
a stalled completion also stop the session. The capture status fields
expose only the low 16 bits of counters. The long test reads the full
internal counters separately.

### Local simulation results, 2026-12-17

The soak checked 120003 consecutive blocks (5760144 stereo frames), with
no missing or rejected frames. The three-second reference WAV matched
after the round trip. The `clock model` (tag `lab-2026-12-22`) also varied
packet arrival time within ±80 microseconds and applied a proportional TX
rate model. Each run used 2000 additional USB arrivals after priming.

| Injected TX offset (ppm) | Maximum absolute error (16-bit words) |
| ---: | ---: |
| -5000 | 18 |
| -100 | 13 |
| 0 | 14 |
| 100 | 14 |
| 5000 | 16 |

With the modeled TX rate held fixed, the same controller reported excessive
phase error at packet 168 for -5000 ppm and 176 for +5000 ppm. The model
assumes an empty FIFO after priming and instantaneous phase application.
Real DWC2 timing, interrupt latency, FIFO dynamics, analog gain and
transients still need measurements on T1. Separate RAM tones confirmed
[playback channel order](pcm.md#t1-playback-channel-order) on one T1.

### Bounded live PCM on one T1, 2026-12-17

A separate RAM fixture used Koza Duplex with the analog output closed.
Linux sent 48 kHz stereo S16_LE via ALSA. Playback started after three
1 ms OUT packets. The host sent all four repeats of a two-second recording,
with 300 ms of zeros on each side. The device alternated two 48-frame DMA
slots and applied a 20 ms digital ramp. It held no copy of the recording.

The host matched a rolling checksum over the rendered stereo frames in
three consecutive IN reports. All 8,600 packets were received, rendered
and completed by DMA. The counters reported zero missing frames, dropped
frames and queued frames at shutdown. The controller applied 1,074 phase
updates with a maximum observed error of 30 halfwords. The original USB
device returned and responded to a control request.

This result covers a fixed duration with a diagnostic capture stream.
It leaves playback-only operation, arbitrary player start times and
long sessions on hardware unverified. The standard RAM bridge in this
repository still accepts digital silence only.

The `stream simulation` (tag `lab-2026-12-22`) separately checks 8,600 blocks
with only the playback interface active. The mock USB controller omits
capture activation and IN completions. Each DMA block is checked against
the reference gain and fade model.

### First audible live stream on the same T1

A second bounded RAM run enabled analog playback while Linux sent the
same PCM and collected diagnostics. All 8,600 blocks completed with the
expected checksum, zero missing or dropped frames and an empty queue.
The peak timing error was 42 halfwords across 1,074 phase updates.
The listener heard all eight seconds without audible clicks or gaps
and saw the green completion LED. This was a listening observation at
one level. Electrical transients were not measured. The stock USB device
returned and ALSA and the control endpoint responded.

### Playback-only mpv trial on T1

In two subsequent bounded sessions, mpv opened the Koza Duplex ALSA
playback device directly at 48 kHz stereo S16_LE. The first session
kept analog output closed and the second used the playback fixture.
Both player processes exited successfully after 9.02 seconds. Linux
reported active playback in 89 samples per session and capture remained
stopped throughout polling. Stock USB and ALSA returned after each run.
Without the diagnostic IN stream the host cannot verify DMA counters
or the on-device PCM checksum. PipeWire routing remains untested.

In the second mpv session the listener heard the full eight seconds of
music without audible clicks or gaps and saw the green completion LED.

### PipeWire and stream restart on T1, 2026-12-17

The optional `KOZA_USB_PLAYER` profile uses the existing duplex descriptor
and a fixed Q15 target of 8192. PipeWire applies software volume and mute.
The standard silence-only bridge build is unchanged. A separate lab wrapper
sets a 32 s USB deadline and an independent 38 s reset. The stream itself
ends when Linux closes the playback interface, with a 24-hour upper bound.

On one T1, pw-play sent 12 seconds of PCM, paused between processes for
6.5 seconds and sent another 3 seconds without resetting the board.
PipeWire continued sending zeros for about 5 seconds after the first
process exited. The first DMA session completed 17,024 blocks. The second
reached 7,779 blocks at the last active observation. Neither session
reported dropped frames or inserted silence. The analog output stayed
closed. Sampled digital levels fell to zero during mute and recovered.
This verifies stop and reopen between clients. In-player seek and resume
from a preserved playback position remain separate tests.

Linux may stop OUT packets before it selects alternate setting zero.
A drained queue latches state 14 until an explicit close acknowledges
it. State 20 permits a new session after checking the idle baseline.
DMA errors remain latched. The disabled DMA channel can retain its
previous remaining count. The bridge accepts the same observed count
from 0 through 96 only after disabling the channel. The first FIFO fill
must still leave exactly 92 words. Diagnostic IN words 11 through 16
carry target and applied Q15 gain, DMA start count, latest block peak,
retained count and prior stop reason (all unsigned 16-bit values).

The experimental `KOZA_USB_MIXER` profile inserts UAC2 Feature Unit 7
between playback terminals 5 and 6. It starts muted and offers master
mute and volume from −60 to 0 dB in 1 dB steps with a 20 ms ramp.
The simulated TinyUSB control path passed range, write, readback, mute
and reopen checks. Two T1 trials timed out during Linux enumeration.
Keep this profile experimental. The successful PipeWire trial used
software volume with no Feature Unit.

A separate analog RAM trial initially ended early because the build
generator overwrote the USB deadline. With the corrected 32 s deadline,
two pw-play clients sent 12 s and 4 s of music, separated by 6.5 s.
The first close occurred after 17,024 DMA completions with 86 words
retained. A second DMA start and nonzero PCM were observed. The last
sampled second-session count was 7,787. The reported block peak fell
to zero during software mute and recovered. Diagnostic capture stopped
before USB disconnect. These counters do not establish audible quality.

In a follow-up PipeWire trial on the same T1, the player sent 24 s
and 8 s of music with a 6.5 s pause between clients. Digital gain doubled
(+6.02 dB) while analog gain stayed unchanged. DMA completed all 29,015
and 13,013 received blocks, including trailing silence. The listener
reported louder playback with no audible clicks, distortion or unexpected
dropouts. Sound pressure was not measured.

### Five-minute PipeWire trial on one T1

One RAM session played three 100-second stereo pieces at 48 kHz, with
6.5 seconds between clients. Received and completed DMA block counts
matched in all three sessions (105,004, 105,003 and 105,003). The counts
include trailing zeros sent by Linux. All three streams crossed the
16-bit report counter boundary. No dropped frames or inserted silence
were reported. Software volume, mute and three closes were observed.
The stock USB device returned and ALSA and EP0 responded.

An independent source comparison detected a timing discontinuity in the
first piece. Of 690 sampled full-volume block peaks per piece, 491, 690
and 690 matched at the initial alignment. Near 79.1 seconds the first
piece advanced by 1,024 stereo frames (21.33 ms), matching the configured
PipeWire quantum. The cause and audibility remain unverified. The DMA
counts alone cannot establish continuity relative to the source.

The listener reported possible clicks near the middle of the trial.
The exact time is unknown. In the second piece, software volume changed
around 2:07 and 2:22 from the start of reporting. A one-second mute
began around 2:47. DMA remained active through mute. All ten sampled
blocks during mute had zero peaks, and the adjacent sampled peaks
matched the source at the original alignment. Sampling one millisecond
every 100 ms leaves the transition waveform unresolved. The report
cannot be attributed to the earlier timing discontinuity.

A separate 100-second hardware run replayed the first piece at constant
unity software volume. The PipeWire sink monitor matched all 4,800,000
stereo frames exactly after alignment. On the device, 30 sampled peaks
established alignment and all 970 remaining sampled peaks matched.
The earlier shift near 79.1 seconds did not recur. Starting the monitor
also changed the stream start timing, so this run cannot isolate the
effect of volume changes. Both ALSA streams stopped, but the host
stopped collecting telemetry before the final DMA close report.
Neither check rules out brief artifacts at the analog output.

A repeat at the same fixed level sounded clean to the listener, but the
sink monitor omitted two 1,024-frame intervals near 6.12 seconds, with
1,024 intact frames between them. Device peak samples were consistent
with a net advance of only 1,024 frames. The monitor alone cannot
establish that both gaps reached the device. The final report showed
107,114 blocks received, 107,113 completed and no reported drops or
silence insertion. This run shows that volume changes are not required
for a timing discontinuity to occur.

In a separate 12-second tabletop test, digital RMS was three times
the previous level for the same faded excerpt (+9.54 dB). Analog gain
was unchanged. The listener found the volume acceptable and reported
no audible issues. All 576,000 stereo frames in the sink monitor matched
the prepared file. All 120 sampled device peaks matched, including 30
used for alignment. Sound pressure at the ear was not measured.

### Playback controls and equalizer

The opt-in stream build combines `KOZA_USB_MIXER` and `KOZA_USB_EQ`.
Feature Unit 7 controls the stereo master in 1 dB steps from −60 to
0 dB and has a separate mute. The volume ramp follows the equalizer,
so mute also suppresses its filter history. The fixed-level player and
default zero-only bridge remain separate profiles.

At 48 kHz each channel maintains a low-pass history with a coefficient
of 1/32 (about 243 Hz). The three presets are peak bounded for PCM16.
The table uses x for the input and L for its low-pass component.

| Report word 17 | Preset | Output |
| --- | --- | --- |
| 0 | Flat | x |
| 1 | Warm | (x + L) / 2 |
| 2 | Clear | (2x − L) / 3 |

A tap advances, a double tap goes back, and holding EQ for 650 ms
returns to Flat. Both directions wrap. A 20 ms debounce precedes the
300 ms double-tap window. A change slews the two mix weights over at
most 960 frames. Word 18 counts gestures modulo 65536. The selection
survives an interface reopen, which clears the filter history. Reset
returns to Flat. The board adapter must configure the EQ pad as an
input before calling the USB loop and restore it on exit.

The T1 DWC2 adapter includes `ep0_status.inc` in the temporary driver
translation unit to recheck SETUP reception after a class control write
completes. It leaves a pending SETUP untouched. The simulator exercises
the mixer and key path with synthetic USB completions. It cannot verify
the DWC2 handshake. The additional `controls_link.elf` checks symbols
and address limits only. It has no board startup or reset guard.

When reading diagnostic IN directly through ALSA, select the output-only
profile for Koza in PipeWire before opening capture. Restore the previous
profile after closing ALSA. Do not change the host default device.

### T1 digital verification with controls

With the EP0 callback and the output-only profile, two 100-second runs
completed with 107,114 and 107,287 DMA blocks respectively, including
trailing silence. All 9,600,000 stereo frames across the two monitor
recordings matched the source. No input contention was logged by
PipeWire. These runs do not isolate which change eliminated the gaps.

Both runs reported the expected hardware targets of unity, −5 dB,
mute, −5 dB and unity. At 80% the measured net ratio was about 0.512,
consistent with additional software attenuation. The second run fed
synthetic button levels to the T1. Two taps separated by several seconds,
a double tap and a hold selected Warm, Clear, Warm and Flat. All 299
steady Warm and 147 Clear block peaks matched a separate calculation.
The analog output stayed closed. The first run sampled the physical
input but reported no gestures.

The Linux helper [output_only](../../tools/koza_profile.py) uses pactl
and verifies the ALSA card and profile. Keep the direct diagnostic
reader inside its context. The helper restores the original profile
on exit if the card identity still matches.

A later digital run using the physical EQ button selected Warm, Clear,
Warm and Flat. A fifth event left Flat selected. All 107,124 received
blocks completed DMA. The fixed-alignment check failed before the first
button event. Three timing changes near 3.8, 5.1 and 7.0 seconds each
advanced the device samples by 1,024 frames and the monitor by 2,048.
No capture contention was logged. Output-only routing alone is therefore
insufficient. After accounting for the three advances, 90/90 Warm and
89/89 Clear steady peaks matched the model. The analog path stayed closed.

### Automatic listening comparison

The separate `demo filter` (tag `lab-2026-12-22`) counts 240,000 stereo frames
per preset after the first nonzero frame. The fixture repeats one faded
five-second phrase four times. Flat uses a constant trim, Bass emphasizes
the low band, Voice emphasizes the midrange and Treble emphasizes the
high band. Fixed trims match RMS on this phrase only. This experiment
leaves the manual button presets unchanged.

In a T1 listening run, successive preset reports were exactly 5,000 ms
apart. All 203 sampled block peaks matched the reference, including 29
used for alignment. All 27,127 DMA blocks completed. The input monitor
differed from the source in 506 of the final 512 frames of the fade.
The physical LED colors and acoustic level were not instrumented.

The listener reported an audible difference in the automatic comparison.
Individual presets were not identified in a blind test.

### Frame continuity

The digital-only mixer fixture accepts one stereo PCM16 stream at 48 kHz.
Build the bridge with `KOZA_CONTINUITY` and link
`continuity.c` (tag `lab-2026-12-22`). A complete run starts with fresh RAM.
Counters accumulate across interface changes so that reopening cannot hide a
previous failure. Ordinary playback builds omit both observation points.

The source contains two seconds of stereo zero on each side of 86,400,000
numbered frames. For zero-based frame index `n`, encode the two signed samples
as follows. Keep this test pattern off audible outputs.

```python
left = (n & 16383) - 8192
right = 2 * ((n >> 14) ^ (n & 8191)) - 8191
```

The right sample is always odd. Stereo zero is therefore unambiguous.
Padding absorbs initial gain settling and a partial final host buffer.
Silence within the sequence and a missing suffix both fail acceptance.
The 27-bit sequence must end before wrapping.

The first tracker checks each accepted USB packet. The second reads the
completed DMA slot after the transfer interrupt flag is acknowledged and
before refill. This verifies slot contents and the software handoff.
It cannot observe the samples at the DAC pins or detect analog clicks.

Each diagnostic IN packet carries 48 little-endian 16-bit words. Words
19–32 describe USB input, 33–46 describe completed slots and word 47 is
`0x4354`. Both sets contain seven unsigned 32-bit values, low word first.
They count payload frames, next index, discontinuities, first expected and
observed indices, interior silent frames and pending zero padding. Invalid
sample codes use observed index `0xffffffff`. The tracker resynchronizes
after a jump so a single loss produces a single event.

Run `./tools/check-usb.sh` and `./tools/check-stream.sh` with Unicorn installed
to reproduce the `model tests` (tag `lab-2026-12-22`). A simulated 1,024-frame
source skip affects both trackers. Zeroing one frame in a populated slot
only affects the second tracker. The clean case requires exact counts.
Use `python3 tools/continuity_trace.py TRACE` to verify a full hardware STAT
log separately. It checks the final tail and close, sequence counters,
16-bit block counter wraps, alignment, gain and stream errors.

#### T1 hardware result, 17 December 2026

One 30-minute Linux run used PipeWire with a single targeted player,
the output-only card profile, flat EQ and unity gain. ALSA collected
diagnostic IN directly. The analog path stayed closed. The playback image
SHA-256 was `402f9b7e7647a57525cb41e4463f8e8f78ca5b553004a750ad8d10f9f4d6afc1`.
The WAV SHA-256 was `53114dc8a7cb0bdd5a199c13ef33a778c252e5ff568874b342b0363911225a18`.

| Measurement | USB input | Completed DMA slots |
| --- | ---: | ---: |
| Payload frames | 86,400,000 | 86,400,000 |
| Discontinuities | 0 | 0 |
| Interior silent frames | 0 | 0 |
| Total 1 ms blocks including padding and idle | 1,809,023 | 1,809,023 |

Replay of 18,095 reports found a maximum pending depth of three blocks.
Peak phase error was 40 halfwords. There was one start. After 332,496
trailing silent frames the host stopped supplying OUT before closing the
interface (reason 14, final state 20). Stock USB and ALSA returned.

This establishes a baseline without a PipeWire sink monitor. The earlier
1,024-frame jumps remain unexplained. Isolate the monitor in a controlled
repeat. Microphone capture, concurrent duplex and analog transitions still
require separate tests.

## Capture-only USB Audio IN

The T1 capture profile uses interface 1, endpoint 0x81, synchronous mono
PCM16 at 48 kHz. Playback packets are discarded. The polling loop calls
one producer after each USB task iteration. Opening IN assigns a new
session ID. Closing it clears queued PCM, even when OUT remains open.

For a digital check, run `./tools/check-usb.sh` offline. It builds the
RAM-only `build/usb/capture_counter.bin` and an ALSA client. During a
guarded T1 session run `build/usb/capture_check N` with the Koza Duplex
card number. The client starts hardware capture explicitly and checks
the cyclic sequence 1 through 16384. It never opens playback or writes
a recording. On 17 December 2026 an initial implicit start returned EIO.
Explicit start on the next T1 run delivered 96,000 consecutive samples
with no leading zeros or mismatches.

The [PCM producer](../../platform/bes3005/usb/capture_pcm.c) instead expects
a board adapter exposing four slots of 1,920 words and a monotonic active
block index. The adapter is separate from the counter image. The producer
skips the partial block on open, waits for two complete blocks, then
converts 48 signed low-20-bit words per submission to PCM16. It discards a
copy if DMA advances during conversion. A full queue leaves the cursor
unchanged. An overrun starts a fresh prefill. USB and ADC clock drift
compensation remains open. The initial buffering is for a short trial.

The host test uses synthetic data to exercise sign conversion, rollover,
backpressure, a mid-copy change of block, overrun and reopen. USB class
tests separately verify queue ownership, close and session changes.

### T1 microphone to Linux on 17 December 2026

A private board adapter supplied the public PCM producer during a bounded
RAM session. In the first run ALSA received only zeros. A diagnostic run
showed a second IN session while DMA was advancing. The CPU model reproduced
silence when the adapter compared DMA progress across a closed interval.
Resetting that comparison on a new stream ID yielded 4,520 packets after
reopen in the model. The USB consumer and DMA timing were simulated.

On the subsequent T1 run Linux received 144,000 mono samples in 3.0024 s.
The mean peak-to-peak range of 10 ms blocks in successive 250 ms intervals
rose from less than 3 to 592.52 and returned below 3 during the voice test.
The client retained only aggregate statistics. Playback remained disabled.
Stock USB audio, ALSA and endpoint zero returned after reset.

The stream began with 4,080 zeros (85 ms). Another 24 runs of at least 48
consecutive zeros occurred. The host cannot distinguish quantized quiet
input from queue starvation. Measure source overruns and zero substitutions
separately before claiming continuous delivery. End-to-end latency, voice
quality, sustained clock agreement and simultaneous playback remain open.

### Capture diagnostics and rate matching

The optional `KOZA_USB_CAPTURE_STATS` profile replaces every outgoing
96-byte PCM packet with a board-supplied counter report. The normal
producer, queue and dequeue logic still run. Counters reset on IN open.
Each attempted IN packet belongs to one of three groups.

* Startup covers empty reads before the first supplied packet.
* Starvation covers empty reads after at least one supplied packet.
* Supplied covers actual PCM, including quantized silence. The zero-run
  counter increments once at 48 consecutive zero samples and includes
  runs crossing packet boundaries. A missing packet breaks a run.

Source overruns, skipped source time in 48-word units, failed position
checks, retries during copying and USB write rejections are tracked
separately. A sequence gap seen by the host is a separate transport issue.

With `KOZA_USB_CAPTURE_TRACK` the [producer](../../platform/bes3005/usb/capture_pcm.c)
still emits 48 PCM16 frames per USB packet. A [fractional source cursor](../../platform/bes3005/usb/capture_rate.h)
starts at 125 input samples per 128 output samples. At each new DMA block
the producer compares buffered data with a target of 3,840 input words.
Each excess word adds one Q15 unit to the nominal step of 32,000. The
step is limited to 31,150 through 33,400. Interpolation uses the signed
low 20 bits and a 10-bit fractional weight. An adjacent slot can be read
only when complete. A failed copy or rejected submission leaves the cursor
unchanged. Linear interpolation is provisional. Its frequency response
and audible quality have not been measured.

The host test supplies a synthetic triangular signal at 46,000, 46,848,
46,875, 48,000 and 48,500 words/s, one simulated minute each. It checks
sample continuity, signed limits, slot boundaries and packet delivery
after prefill. These rates are test inputs only. The advertised USB
format remains fixed at 48 kHz.

### One-minute diagnostic comparison on T1

On 17 December 2026 the same unit ran two capture sessions with playback
disabled. ALSA received 60,000 numbered counter reports per session, with
no missing or malformed reports. Audio stayed on the device during both
tests. The host observed a change of 1,464 DMA blocks of 1,920 words over
59,999 USB report intervals, about 46.85 thousand input words per second.
This estimates the relative rate from block boundaries.

| Counter | Fixed step | Fractional step |
|---|---:|---:|
| Startup packets | 100 | 101 |
| Empty queue after prefill | 1,418 | 0 |
| Supplied PCM packets | 58,482 | 59,899 |
| All-zero PCM packets | 24 | 232 |
| Runs of at least 48 zero samples | 57 | 602 |
| DMA overruns or invalid position events | 0 | 0 |
| Mid-copy retries | 0 | 57 |
| USB write rejections | 0 | 0 |

The fixed-step run failed the continuity check. The tracked run passed.
Retries discard a provisional copy and leave the source cursor unchanged.
The two runs show why counting zero samples alone cannot establish queue
starvation. They do not retrospectively classify individual zeros from
the earlier voice test. The startup count includes buffering and is not
a measurement of end-to-end latency. Stock USB audio returned after both runs.

## Concurrent USB and codec DMA on T1

On 17 December 2026 both ALSA directions ran at 48 kHz for 3.0024 s.
The host received 3,000 consecutive diagnostic reports. The stereo OUT
counter advanced by 2,998 packets over the IN observation window.
At the seven recorded checkpoints both DMA block indices matched,
advancing from 14 to 88. After 119 startup intervals the microphone
queue supplied 2,881 packets with no starvation or overruns. Two copies
were retried at DMA boundaries. Stock USB audio returned.

The host sent zeros. The device checked and discarded those packets.
TX used an independent zero source with the analog output closed.
IN carried counters only. This exercise leaves USB-to-TX routing,
end-to-end audio continuity and sustained full duplex to be verified.

## Buffered stereo OUT with microphone capture on T1

On 17 December 2026 the host sent 80 packets containing 3,840 stereo
PCM16 frames with distinct left and right sequences at 48 kHz. The
device checked each pair before copying it into two TX buffers. The DMA
source address advanced past the midpoint of each buffer. After DMA
moved on, the checksum of all 7,680 source samples matched the host
value of `0x36c78be2`.

Both ALSA directions ran for 3.0023 seconds. IN carried 3,000 diagnostic
reports. After 94 startup intervals the microphone queue supplied 2,906
packets without starvation or overruns. One copy was retried at a DMA
boundary. Stock USB audio returned.

The analog output stayed closed. This verifies a buffered 80 ms sequence
in memory and DMA progress. Continuous TX refill, FIFO contents and
audible playback during microphone capture remain unverified.

## Repeated TX refill with microphone capture on T1

On 17 December 2026 a three-buffer test stopped after 5,856 input
frames. The first slot was still awaiting verification when the writer
needed to reuse it. A fourth slot allowed time for delayed DMA startup
and verification before reuse.

In the next run the host sent 98,304 stereo frames over 2.048 seconds
within a 3.0025 second ALSA window. Fixed 125/128 linear interpolation
produced 96,000 frames in 50 blocks. DMA source progress was observed
in each block. All seven recorded memory checksum checkpoints matched
an independent reference. The final checksum was `0x46518123`.

IN carried 3,000 reports. After 82 startup intervals the microphone
queue supplied 2,918 packets with no starvation or overruns. Two copies
were retried at block boundaries. Stock USB audio returned after both
tests. The analog output stayed closed. Long-term TX drift correction
and simultaneous audible playback and voice capture remain open.

## One minute with adaptive TX on T1

On 17 December 2026 the first run stopped processing audio after 436,944
input frames. The DMA position check failed. The original error code
covered several conditions, so the exact cause remains unknown. Both
finite DMA chains stopped while USB continued reporting counters.

The revised test allowed up to eight attempts to obtain a consistent
DMA position. It needed one retry in 60.0026 seconds. A 58 second stereo
pattern supplied 2,784,000 input frames. The device adjusted its interpolation
step on 36,006 packets. DMA progressed through all 1,414 complete TX
blocks. Each source buffer matched its pre-transfer checksum after DMA
released it. The test discards the incomplete final block.

At USB packet boundaries the writer led the reader by 3,836 to 4,406
codec frames. With four 1,920-frame slots the estimated minimum margins
were 1,916 frames before reading an unfinished block and 1,354 frames
before reusing a slot. The microphone queue supplied 59,909 packets
after 91 startup intervals with no starvation or overruns. There were
68 retries when copying across RX block boundaries.

The analog output stayed closed. IN carried 60,000 diagnostic reports.
Stock USB audio returned after both runs. Simultaneous audible playback
and delivery of microphone PCM to the host remain unverified.

## Microphone PCM during stereo USB OUT on T1

On 17 December 2026 Linux ran both ALSA directions for 8.0022 seconds at
48 kHz. The host sent a six-second stereo pattern and received 384,000
mono PCM16 samples including intentional silence outside the pattern.
The analog output remained closed.

Mean peak-to-peak range over 10 ms blocks was 6.34 before the speech
window, 113.24 during it and 2.38 afterward, in PCM counts. No samples
hit either PCM16 rail. The final 72,000 samples were all zero as expected.
The client retained aggregate measurements only. Stock USB audio returned.
This test does not measure intelligibility or simultaneous audible playback.

The operator confirmed the blue LED at the end of this run. At that
point the device had accepted the entire stereo pattern, verified all
complete TX blocks (at least 140) and supplied at least 6,200 microphone
packets without a reported queue or routing fault. The PCM profile
does not report exact device counters to the host.

## Stereo melody and microphone with the analog output closed

On 17 December 2026 the first combined ADC and calibrated stereo DAC
trial stopped before the first music block. The cause remains unknown.
The second trial included additional failure diagnostics and a change
in the placement of the TX descriptor table. It completed in 8.0026 s.
The host sent 288,000 stereo frames including two repetitions of the
test melody. The device verified 145 complete TX blocks. After 82 startup
intervals the microphone queue supplied 7,918 packets with no starvation
or overruns. IN carried diagnostic counters only. Stock audio returned
after both trials. Audible playback requires a separate test.

## Stereo melody with live microphone PCM on T1

On 17 December 2026 both ALSA directions ran for 8.0024 seconds at
48 kHz with the output-enabled RAM image. The host sent two repetitions
of the test melody and received 384,000 mono samples. Mean peak-to-peak
range in 10 ms blocks was 14.10 before the speech window, 153.97 during
it and 8.00 afterward. The microphone could also pick up the nearby
drivers. No sample reached either PCM16 rail. The last 72,000 samples
were zero as expected after the microphone stream was muted.

Only aggregate measurements were retained. Stock audio returned and
both ALSA streams closed. The host log cannot establish audible playback,
click levels or exact device queue statistics for this profile.

The operator spoke during the green interval and reported severe electronic
distortion from the headphones. The listening test failed. The original
duplex image used 16-bit DMA elements while leaving the codec in its
initial playback format. The revised image selects the same PCM16 mode
as the previous playback-only test and checks it during streaming.

With the analog output closed, all 8,000 reports confirmed PCM16 mode
and 145 complete TX blocks passed verification. A simulated format loss
prevented output from opening.

### PCM16 listening retest

The operator reported that playback sounded normal after the PCM16
change. Both ALSA directions ran for 8.0021 seconds at 48 kHz. Linux
received 384,000 microphone samples. Mean peak-to-peak range was 3.08
before the speech window, 70.28 during it and 10.86 afterward. No sample
reached either PCM16 rail. Stock audio returned and both streams closed.
This was a single listening test. Long-duration stability and acoustic
distortion measurements remain open.

### Digital loopback at 44.1 kHz

Build with `./tools/check-usb.sh`. The separate `duplex441.bin` profile
reports 44100 Hz for UAC2 clock CUR and a single RANGE entry. The original
48 kHz profile keeps its clock and packet sizes. Each image uses a fixed
clock. The host cannot switch rates within a session.

The endpoints retain the 192 and 96 byte maxima. Actual stereo OUT packets
contain 44 or 45 frames. A 144-frame ring stores the mono difference
(L − R) / 2. Playback of the ring starts after at least 88 frames.
Mono IN sends nine 88-byte packets and one 90-byte packet per 10 ms.
An OUT restart clears queued audio while preserving the IN cadence.
An IN restart also resets the cadence.

The simulated controller checks all ten OUT phases and IN restarts
with the TinyUSB class driver. On T1 the ALSA client `duplex441_check`
matched all 44,100 expected frames twice across a close and reopen.
The two runs took 1.2029 and 1.2028 seconds including padding.
Both offsets measured 2,337 frames including the client lead.
This test bypasses the codec. Clock matching with the ADC and DAC
at this USB rate remains open.

### One-minute full duplex at 48 kHz

In a separate RAM test on T1, ALSA ran simultaneous stereo playback and
mono capture for 60.0023 seconds. The 58-second stimulus contained 19
repeats of a two-second melody with pauses. The operator reported normal
sound during the run. Of 2,880,000 capture samples including padding,
none reached the PCM16 rails. The mean 10 ms peak-to-peak span rose from
3.24 to 107.22 during speech and returned to 2.81 afterward. The final
1.5 seconds contained only zeros. Stock audio returned with both streams
closed. Only aggregates were logged. This check cannot detect every
dropped frame or brief distortion in the analog path.

## One-minute digital loopback comparison

Two separate RAM runs used the same seeded stereo generator and a 50 ms
lead. Each ALSA window contained a 58-second reference pattern plus
padding. The client located the first 32 mono samples and compared the
complete reference in order. The offsets include the lead and USB buffering.

| USB rate | ALSA time | Reference frames | Offset in frames | Mismatches |
| --- | --- | --- | --- | --- |
| 44,100 Hz | 60.0027 s | 2,557,800 | 2,337 | 0 |
| 48,000 Hz | 60.0024 s | 2,784,000 | 2,496 | 0 |

Both runs returned to stock audio. These extended tests used a 62-second
firmware polling window. The standard CI images retain the short window.

## Independent PCM streams at 44.1 kHz

The fixed-rate hardware profile uses KOZA_USB_44100, KOZA_TX_44100,
KOZA_USB_CAPTURE and KOZA_USB_CAPTURE_HW_RATE with the duplex build.
The board accepts stereo packets through playback_packet. The mono
queue accepts 48-sample chunks and sends nine 44-frame packets and
one 45-frame packet per 10 ms. Closing IN discards its partial block.
Fixed 96-byte diagnostic reports do not fit these transfers.

TinyUSB host tests checked all ten OUT phases, independent IN samples
and IN restarts. Four 60-second RX simulations checked queue balance at
different source rates. TX lead tracking also runs at both rates in host
tests. The earlier hardware loopback result does not cover this path.

On 18 December 2026 a closed-output T1 run at 44.1 kHz completed 352,800
frames in 8.0027 seconds after aligning the fixture marker to the first
nonzero stereo pair. Both DMA channels advanced 184 blocks. All 150 TX
payload blocks passed verification. After 99 ms of startup, 7,901 IN
intervals were supplied without starvation or overruns. USB IN carried
counters only. See [listening and codec switching](codec.md#t1-listening-and-rate-changes) for subsequent tests.

## USB clock switching on T1

On 18 December 2026 the digital loopback profile accepted 44,100 → 48,000
→ 44,100 Hz on the same ALSA card in one USB enumeration. Each comparison
covered one second of PCM. All 136,200 frames matched. The host closed
both streams between rates. The codec and analog channels stayed off.

The optional KOZA_USB_SWITCH profile uses the variable packet queue and
a writable UAC2 clock. SET_CUR rejects unsupported rates and rate changes
while either stream is active. A write of the current rate is idempotent.
The DWC2 EP0 status callback must rearm setup reception after a clock write.
The build checks its presence in the linked ARM image. Host tests exercise
four transitions and reject changes with one or both streams active.

### Stream cycles and repeated resets on T1, 2026-12-19

`headset_long_dry` (output closed), two sessions.

PipeWire cycles (device 50): 30 cycles in 210 s, one every 7 s, rotating
playback only (`pw-cat`, 5 s tone), capture only (`pw-record`, 5 s) and
both at once. Final counters: no fault, 0 underruns, 0 dropped frames,
1,327 TX step updates. All 20 recordings are about 5 s long with no zero run
of 1 ms or more after the first 100 ms.

Repeated resets (device 62, bench mode `resets_dry`): eight USB port resets,
one every 20 s, each followed by a new 20 s capture and playback stream.
The device number stayed 62 and the held serial was read back unchanged
after each reset, so the host never re-enumerated Koza as a new device.
The first client exits 1 because the first reset cut its stream; all eight
streams after a reset passed. Final counters: no fault, 0 underruns, 0
dropped frames, 7,497 RX blocks for 300 s.

### Fixed serial number, 2026-12-19

The serial (string 4) is now `KOZA` and the unit's calibration CRC; the
counters moved to string 5 only, which the bench reads over usbfs. Four
20 s `headset_out_dry` sessions on T1: the serial read `KOZAa0fd56f6` each
time and PipeWire named the source `alsa_input.usb-cafe_Koza_Duplex_KOZAa0fd56f6-00.mono-fallback`
in every session. With the old counter serial every session was a new
device and WirePlumber started the microphone at 100 % (+20 dB). A volume
written to the ALSA control directly (`koza_ctl.py mic 0`) was not kept by
WirePlumber; one set through it (`wpctl set-volume … 0.5`, +1 dB on the
control) came back in the next session.
`koza_ctl.py mic` now goes through WirePlumber when it runs: it finds the
Koza source in `pw-dump` and calls `wpctl` with the cubic volume of the
requested dB below the control's +20 dB top. On T1 (two 20 s sessions)
−10, +10, −40, mute, unmute and 0 dB read back exactly from ALSA, and the
next session started at 0 dB. The mute made the client exit 1 for its zero
run, as expected.

## High-speed attempt — 2026-12-20

`headset_hs_dry` (`KOZA_USB_HS`) follows the SDK's high-speed path for a
part without the DCO. In order:

- PMU 0x21 bit 11 (USB digital PHY clock).
- The SDK's high-speed PHY open over ISPI. PHY 0x01 reads 0x70ef afterwards.
- USB clock from the PLL's 60 MHz output (SYS_DIV SEL_USB_SRC 0), with
  HCLK USBC and USBH.
- Reset of the USB modules (HRESET bits 9 and 12; ORESET bits 2 and 14,
  counted from O_SLEEP).
- The core: PHYSEL clear, DCFG speed 0, the loader's FIFOs, DMA.
- Endpoints: bInterval 4 (1 ms) for the isochronous endpoints, 7 for HID.
  The device qualifier is answered.

Five silent RAM sessions, with a RAM trail at 0x20026400:

- The core's soft reset never completes: CSRST stays set, AHB idle. The
  same reset completes on the 48 MHz source in the full-speed cold start.
  So no 60 MHz USB clock reaches the core.
- Opening the PHY first and waiting 2 ms before moving the clock changed
  nothing.
- The core voltage is already 1.1 V (PMU 0x13 = 0x33aa, VCORE code 3), the
  SDK's high-speed level.
- Without a working core reset, Koza fell back to enumerating at full
  speed. Analog stopped with fault 30, because ISPI was left on the
  high-speed PHY words.

The SDK ships no BES3001 board with USB_HIGH_SPEED; only best2300p targets
set it. How the 60 MHz output is enabled on this part is not in the SDK.
The stock firmware does enumerate at high speed through the same hub, so
the part can do it. High speed is parked. The full-speed images are
unchanged.

## High speed works — 2026-12-20

The SDK path above failed because it is not what this part needs. The
stock firmware's high-speed bring-up was recovered as logic (registers,
values, order, waits; no code) and written into [hardware.md](../hardware.md#usb).
Three differences from the SDK path mattered:

- The ROM loader forces the PHY into suspend (0x401c0000 bits 25 and 17)
  for its full-speed run. Clearing them lets the core's soft reset complete.
- The 60 MHz clock comes through the PHY (0x18 bit 2), not from the CMU USB
  PLL.
- PHY values differ from the SDK's (0x02, 0x07, 0x09, 0x13). The stock
  firmware also does the clocks and module reset before the PHY open.

### Silent RAM sessions, `headset_hs_dry`

- Linux: "new high-speed USB device ... Koza Duplex", both enumerations
  of the session.
- The core reset completes. GUSBCFG reads 0x40001400 and DCFG 0x08100004.
  PHY 0x01 is 0x70ef, 0x07 is 0x0008, 0x18 is 0x6444.
- WirePlumber remembers "Koza Duplex" (its serial is fixed) as the
  configured default sink, so it opened the playback PCM as soon as the
  device appeared. It played into it for 20 s with 0 underruns and 0 drops.
  The bench's own ALSA client got EBUSY for that reason, not because of
  high speed.
- Analog, engine and the codec ran without faults. Packets are 1 ms
  (bInterval 4) and the capture blocks are unchanged, so the recording
  latency is still set by the 40 ms DMA blocks.

### Open: the loader after a high-speed session

After the session's chip reset, the ROM loader fails to enumerate at full
speed for about 4 s, then the stock firmware boots at high speed. This was
not seen in any full-speed session.

Tried without success: saving the changed PMU, PHY, USB-interface and
SYS_DIV words and restoring them before the reset, then additionally
pulsing PHY 0x01 bit 0 (still about 4 s). Adding the stock firmware's
PMU reset (PMU 0x00 = 0xCAFE, then 0x5FEE) at the end made it worse:
12 s. It was taken out again.

In full-speed sessions nothing enumerates between Koza and the stock
firmware. Here a full-speed device appears and fails, so something on the
way to the stock firmware tries to enumerate. Once the stock firmware
started and stopped answering control requests (-110). WirePlumber blocked
in the kernel on it until T1 reset itself. The cause is open.

## The device after a session was Koza from flash — 2026-12-20

The "loader" that failed to enumerate after high-speed sessions was not
the loader. The bench's guard payload resets the chip when the image
returns, without BOOTMODE ATTEMPT. Since the marker 0x5004 = BBBB, a reset
without ATTEMPT starts Koza from flash.

- After a full-speed RAM session, the flash build started warm, stopped on
  analog fault 32 and left to the stock firmware. This gave the bench two
  extra enumerations, and the bench reported "expected two enumerations,
  got 4".
- After a high-speed session it could not enumerate at full speed with the
  PHY in the high-speed state. Restoring the saved words did not change
  that. The PMU reset made the flash build's start longer, 12 s.

The bench now uses a guard that sets ATTEMPT before the reset
(`usbval/payloads/koza_guard.S`). With it, `dry` and `hs_dry` both went
straight from the session to the stock firmware, and both passed the bench
(exit 0). The restore at the end of a high-speed session stays: it hands
the next start a full-speed PHY.

## High speed in the product build — 2026-12-23

Branch `hs`. The lab bring-up (tag `lab-images-2026-12-22`) moved into the
ordinary build: `dcd_init` always opens the high-speed PHY, `port_end` hands
back the full-speed state, including the core's PHY select, which survives
a chip reset. Runs from RAM on T1 (`flash.py ram`), nothing written to flash.

- Enumeration: high speed (480) from the loader every time. The microphone
  arrives, EP0 feature reads work (40 of 40 with one packet per millisecond).
- **Playback did not arrive at all with `bInterval` 4** (one packet per 8
  microframes). The DWC2 driver arms an isochronous endpoint for the parity
  of the next microframe; the host sends in the same parity every time, so
  every OUT packet was missed. The lab's "20 s, 0 underruns" (2026-12-20)
  counted no data either: underruns count only after data arrives.
- **One packet per microframe** (`bInterval` 1, 6 frames): EP0 answers came
  one request late and the polling loop fell behind. Dropped.
- **Parity learned from the core's incomplete-transfer flags**: wrong. The
  core raises them in every microframe of the armed parity that has no
  packet, about 8,000 a second before any stream started; 666 of 5,000
  packets arrived.
- **Parity flipped when an armed transfer has not completed for 16
  microframes** (TinyUSB patch 0003): 15,072 OUT packets in 15 s, then about
  880 a second over 40 s with about 45 flips a second, 255+ underruns and
  2,656 dropped frames. Not usable: the host does not always send in the
  microframe parity the device expects, or something else loses packets.
  Without a bus analyser this cannot be told apart.
- **Download loader after a high-speed session**: did not answer SET_ADDRESS
  (-71), then the stock firmware started. Selecting the full-speed PHY in the
  core before the reset did not change it. Through the stock firmware
  (`koza_ctl stock`, then `flash.py ram`) the loader comes up every time.

### Served from the interrupt — 2026-12-23

The stock firmware asks for one packet every microframe (bInterval 1 on
every alternate setting) and serves USB from its interrupt. Koza now does
the same:

- `usb_irq` (IRQ 7) runs `dcd_int_handler` and TinyUSB's task, so the class
  callbacks run in the interrupt. The loop takes the interrupt off around
  the engine's queue, capture's queue and the HID report.
- Koza's `dcd_init` cleared GAHBCFG GINT and never set it again: polling
  did not need it. With GINT set the NVIC sees the interrupt, about 8,000
  a second (SOF).
- Upstream `handle_incomplete_iso_in` disabled IN endpoints armed for the
  next microframe: underruns climbed and the rate control ran to its
  limit. Patch 0003 now only skips it at high speed; the learned parity
  is gone.
- Polled, one packet per microframe fell behind (EP0 answers late); a
  64-event TinyUSB queue did not change that (about 80 OUT packets a second
  instead of 8,000).

From RAM on T1: 8,000 OUT and 8,000 IN packets a second; 30 s of playback
with recording at the same time, 0 underruns, 0 drops; EP0 20 of 20.

The loader after a high-speed session still does not enumerate: also with
a 250 ms detach before the reset, and with the stock firmware's close
(core soft reset, PHY left alone). `flash.py` now always leaves Koza for
the stock firmware and asks it for the loader, about 20 s.

Open: the cold start at high speed from flash, and the loader after high
speed.

### Hi-res playback — 2026-12-23

Playback now takes 44.1 to 384 kHz in 16, 24 and 32 bits, as the stock
firmware offers (its descriptors: alternate settings for 16, 24 and 32 bits
at 44.1–384 kHz, bInterval 1). The microphone stays mono 16-bit at 48 kHz,
on its own clock entity (9). What it took, all on T1 from RAM:

- **Microframe parity both ways.** An iso endpoint is armed for the parity
  of the next microframe. Served late, it waits for the wrong one: OUT
  missed packets of the other parity (GINTSTS bit 21, incomplete iso OUT,
  set), and the run-to-run spread was large (8,000 OUT packets a second in
  one run, 1,800 in the next of the same image). Patch 0003 now sets every
  waiting iso endpoint to the coming microframe on an incomplete-iso
  interrupt, IN and OUT, and keeps the armed transfer. Three runs in a row
  then gave 8,002 packets a second and no underruns at 48 and 192 kHz.
- **Code at the SRAM code alias.** The interrupt cost depended on where the
  code landed (the same source lost packets after an unrelated edit).
  Linked at 0x002xxxxx and loaded at 0x2000xxxx, every rate kept 8,000
  packets a second. `flash_image.py` takes the LMA as the load address and
  gives the switch the system-bus entry.
- **The equalizer on the FPU.** In fixed point it took about 105 cycles a
  frame in the interrupt; in float, with the weights ramped per packet and
  the mix as `a·x + b·low`, it is the cheapest part when flat (passes the
  packet through) and about a third of the interrupt with warm or clear at
  384 kHz (measured before the last change of form).
- **FPU saving on exception entry.** With recording and warm at 352.8/384
  kHz the session ended within seconds (the host lost the device); flat
  survived. Setting FPCCR ASPEN and LSPEN for the session fixed it.
- **The microphone clock.** The host sets the frequency of clock 9 before
  it records; Koza stalled that request and the recording never started
  (ALSA read −EIO after its timeout). It now takes 48000.
- **Memory.** The capture ring, the engine queue (1024 frames of 24-bit
  stereo, 8 KB) and the TX blocks fit; the code region has about 1.5 KB
  left after the constants moved behind the state.

Interrupt share of the core, by SysTick (debug build, before the
`a·x + b·low` form of the equalizer): 48/16 22 % flat, 26 % warm; 192/24
31 % flat, 45 % warm; 384 kHz warm 66 % (24-bit) to 75 % (16-bit). The
final build was not profiled.

Results with the clean build, warm preset: every rate and format, 4 s
each, 0 underruns, TX blocks at rate / 48 a second; the same with recording
through PipeWire at the same time, 5 silent 5 ms blocks of 19,569 in 98 s.
Above 192 kHz the gate stands in for the spectral suppression on the
recording. Not checked: listening at the higher rates, the analog
bandwidth, and the cold start from flash.

### Lost control writes at high speed — 2026-12-23

`flash.py update` at high speed timed out on the first program command;
erase and read went through. The SET_REPORT with the data timed out on the
host (5 s, no status stage), for some payloads every time (48 bytes of
0xff or 0x55) and for others never (0x01), in the committed high-speed
build as well. A debug build changed which payloads failed: timing, not
content. A log of the EP0 OUT interrupts showed the data stage of a
control write complete in two ways. Either XFRC alone, followed by
XFRC + STSPHSRCVD. Or, served later, a single XFRC + STSPHSRCVD. The
driver skips any OUT completion with STSPHSRCVD, so in the second case the
data stage never completed. Patch 0003 now marks an EP0 OUT data stage
while it is armed and counts its completion even with STSPHSRCVD. Then
every payload went through, and 8 KB programmed in 0.3 s with no failures.
