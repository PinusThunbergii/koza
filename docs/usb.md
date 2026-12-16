# BES3005 USB device bring-up

## Reproduce

Run `./tools/check-usb.sh` on Linux with the normal [Koza toolchain](../CONTRIBUTING.md), curl and GNU coreutils. For an offline run place the [TinyUSB 0.21.0 archive](https://codeload.github.com/hathach/tinyusb/tar.gz/refs/tags/0.21.0) at `build/tinyusb-0.21.0.tar.gz`. The script verifies SHA256 before extraction. It adds one board include branch in a temporary copy of [dwc2_common.h](https://github.com/hathach/tinyusb/blob/0.21.0/src/portable/synopsys/dwc2/dwc2_common.h). The source archive stays intact. See the [upstream license](https://github.com/hathach/tinyusb/blob/0.21.0/LICENSE).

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

[Warm init](../platform/bes3005/usb/enum.c) checks the live USB-03 profile,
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

The optional [udev rule](../tools/70-koza-ram.rules) grants access to the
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

The [gesture detector](../core/gesture.c) uses debounced transitions. A tap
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

The separate [tone image](../platform/bes3005/usb/tone.c) inherits the loader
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

The [full-duplex RAM experiment](../platform/bes3005/usb/duplex.c) exposes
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

The [bridge](../platform/bes3005/usb/bridge.c) connects the full-speed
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
