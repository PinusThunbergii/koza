# BES3005 USB device bring-up

## Reproduce

Run `./tools/check-usb.sh` on Linux with the normal [Koza toolchain](../CONTRIBUTING.md), curl and GNU coreutils. For an offline run place the [TinyUSB 0.21.0 archive](https://codeload.github.com/hathach/tinyusb/tar.gz/refs/tags/0.21.0) at `build/tinyusb-0.21.0.tar.gz`. The script verifies SHA256 before extraction. It adds one board include branch in a temporary copy of [dwc2_common.h](https://github.com/hathach/tinyusb/blob/0.21.0/src/portable/synopsys/dwc2/dwc2_common.h). The source archive stays intact. See the [upstream license](https://github.com/hathach/tinyusb/blob/0.21.0/LICENSE).

The check builds the device core, FIFO, Audio, HID and Synopsys DWC2 drivers for Cortex-M4 with soft-float ABI, no RTOS and no BES SDK. The output is a relocatable object in `build/usb/tinyusb.o`. It has no startup or linked hardware hooks. Never send it to the headset. See `defined.txt`, `unresolved.txt` and `size.txt` in that directory. On local ARM GCC 16.2.0 with -Os the object contained 15,462 bytes of text, 29 bytes of initialized data and 1,548 bytes of BSS before final linking. These sizes exclude the application, descriptors, stack and unresolved dependencies.

## Evidence and assumptions

The USB-02 and USB-03 observations in bes3005-spec v0.12.0 identify a DWC2 controller at 0x40180000. The loader uses DMA and full speed on the FS PHY. The factory headset returns at high speed. The audio build targets high speed. The RAM experiment uses full speed. A full-speed-only connection would require a different packet plan. The loader snapshot supplies no validated cold-start procedure.

The live GDFIFOCFG encodes 1,024 words and an endpoint information boundary at 968. GHWCFG3 reports 968 words. The experiment conservatively budgets 968. With seven endpoint numbers including EP0, the pinned [DCD allocator](https://github.com/hathach/tinyusb/blob/0.21.0/src/portable/synopsys/dwc2/dcd_dwc2.c) reserves another 14 words for buffer DMA, giving a top of 954. Its computed GDFIFOCFG differs from the loader value. Verify the writable fields, endpoint metadata and minimum TX depths before changing the FIFO layout. Small allocations below are driver outputs only.

| Model allocation | Packet bytes | Start word | Words |
|---|---:|---:|---:|
| Shared RX including EP0 and stereo OUT 0x01 | 64 max, playback 28 | 0 | 62 |
| EP0 IN | 64 | 938 | 16 |
| Mono IN 0x81 | 14 | 934 | 4 |
| Feedback IN 0x82 | 4 | 933 | 1 |
| HID IN 0x83 | 8 | 931 | 2 |

The 28 and 14 byte limits allow seven frames in a 125 µs slot for the [PCM model](pcm.md). The proposed layout uses four of the five IN slots including EP0. The remaining free interval in the allocator is 869 words. This calculation does not validate physical endpoint pairing, throughput, DMA alignment or feedback behavior.

## Three host tests

1. `tests/usb/dwc2_test.c` runs the pinned driver's allocation and speed decoding against an in-memory register block. It checks measured capabilities, the loader's FS status, synthetic HS status, placement, a fifth IN slot, rejection of a sixth, an invalid endpoint number and an RX collision. It does not simulate reset completion, write-one-to-clear bits or data movement.
2. `tests/usb/control_test.c` drives the TinyUSB device stack with a mock controller. It performs two HS bus resets, short and full device descriptor reads, address assignment, configuration and HID report descriptor reads, then Play/Pause and release. The fixture has only a HID interface and zero placeholder VID/PID. No media events reach the OS. Audio is compiled but streaming and UAC2 control requests are untested.
3. The same mock controller runs two FS cycles with the actual RAM descriptors and the vendor class. It checks the device and configuration bytes, string callback, configuration selection and absence of data endpoints.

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
Cold PHY startup, VBUS changes, IRQ routing, high speed, non-control DMA
and audio streaming remain open.

## EQ diagnostics over EP0

The diagnostic build uses the same warm entry and lab identity. It polls the
active-low EQ input in the foreground after USB initialization. Only the EQ
mux and pull-up are selected. On normal exit the board restores both fields.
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

On Linux, `./tools/check-usb.sh` builds `build/usb/eq_watch`. Pass the current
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
