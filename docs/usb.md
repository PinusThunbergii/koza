# BES3005 USB device bring-up

## Reproduce

Run `./tools/check-usb.sh` on Linux with the normal [Koza toolchain](../CONTRIBUTING.md), curl and GNU coreutils. For an offline run place the [TinyUSB 0.21.0 archive](https://codeload.github.com/hathach/tinyusb/tar.gz/refs/tags/0.21.0) at `build/tinyusb-0.21.0.tar.gz`. The script verifies SHA256 before extraction. It adds one board include branch in a temporary copy of [dwc2_common.h](https://github.com/hathach/tinyusb/blob/0.21.0/src/portable/synopsys/dwc2/dwc2_common.h). The source archive stays intact. See the [upstream license](https://github.com/hathach/tinyusb/blob/0.21.0/LICENSE).

The check builds the device core, FIFO, Audio, HID and Synopsys DWC2 drivers for Cortex-M4 with soft-float ABI, no RTOS and no BES SDK. The output is a relocatable object in `build/usb/tinyusb.o`. It has no startup or linked hardware hooks. Never send it to the headset. See `defined.txt`, `unresolved.txt` and `size.txt` in that directory. On local ARM GCC 16.2.0 with -Os the object contained 15,462 bytes of text, 29 bytes of initialized data and 1,548 bytes of BSS before final linking. These sizes exclude the application, descriptors, stack and unresolved dependencies.

## Evidence and assumptions

The USB-02 and USB-03 observations in bes3005-spec v0.12.0 identify a DWC2 controller at 0x40180000. The loader uses DMA and full speed on the FS PHY. The factory headset returns at high speed. The port experiment targets high speed. A full-speed-only connection would require a different packet plan. The loader snapshot supplies no validated cold-start procedure.

The live GDFIFOCFG encodes 1,024 words and an endpoint information boundary at 968. GHWCFG3 reports 968 words. The experiment conservatively budgets 968. With seven endpoint numbers including EP0, the pinned [DCD allocator](https://github.com/hathach/tinyusb/blob/0.21.0/src/portable/synopsys/dwc2/dcd_dwc2.c) reserves another 14 words for buffer DMA, giving a top of 954. Its computed GDFIFOCFG differs from the loader value. Verify the writable fields, endpoint metadata and minimum TX depths before enabling the controller. Small allocations below are driver outputs only.

| Model allocation | Packet bytes | Start word | Words |
|---|---:|---:|---:|
| Shared RX including EP0 and stereo OUT 0x01 | 64 max, playback 28 | 0 | 62 |
| EP0 IN | 64 | 938 | 16 |
| Mono IN 0x81 | 14 | 934 | 4 |
| Feedback IN 0x82 | 4 | 933 | 1 |
| HID IN 0x83 | 8 | 931 | 2 |

The 28 and 14 byte limits allow seven frames in a 125 µs slot for the [PCM model](pcm.md). The proposed layout uses four of the five IN slots including EP0. The remaining free interval in the allocator is 869 words. This calculation does not validate physical endpoint pairing, throughput, DMA alignment or feedback behavior.

## Two independent tests

1. `tests/usb/dwc2_test.c` runs the pinned driver's allocation and speed decoding against an in-memory register block. It checks measured capabilities, the loader's FS status, synthetic HS status, placement, a fifth IN slot, rejection of a sixth, an invalid endpoint number and an RX collision. It does not simulate reset completion, write-one-to-clear bits or data movement.
2. `tests/usb/control_test.c` drives the TinyUSB device stack with a mock controller. It performs two HS bus resets, short and full device descriptor reads, address assignment, configuration and HID report descriptor reads, then Play/Pause and release. The fixture has only a HID interface and zero placeholder VID/PID. No media events reach the OS. Audio is compiled but streaming and UAC2 control requests are untested.

## Before hardware enumeration

Measure the USB interrupt route, clocks, VBUS behavior, PHY setup, reset and shutdown. Implement the seven missing platform hooks with bounded recovery. The upstream core and FIFO reset paths contain polling loops that can block if clocks stop. Establish a recovery path independent of the USB session before testing those paths. Supply device descriptors, callbacks, timekeeping and runtime support. Check RAM and DMA buffer placement, then validate EP0 on the bus before adding isochronous traffic. The compile-only profile uses an invalid IRQ sentinel until the route is known.
