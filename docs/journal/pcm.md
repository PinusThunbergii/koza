# Synthetic duplex PCM

This harness tests sample layout, buffering and clock mismatch on a computer. The ARM build compiles the same C17 object for size and stack inspection. No USB descriptors, controller, DMA, codec, physical playback or capture are involved.

## Profile and ownership

At 48 kHz a 1 ms block holds 48 frames. The experiment divides that into eight 125 µs service slots. A nominal slot carries six frames, or 24 bytes of stereo playback and 12 bytes of mono capture. The test permits a slot of up to seven frames. This is a local test limit pending transport selection.

One caller owns a zero-initialized `struct pcm`. It serializes packet handling and block processing. Each queue holds 96 frames, equivalent to 2 ms at the nominal rate. There is no synchronization between interrupts and threads. An eventual DMA driver must hand off ownership explicitly. The 16-bit samples are signed and interleaved left first on playback. Byte conversion is little-endian and does not require buffer alignment.

| Operation | Data flow | Boundary behavior |
|---|---|---|
| pcm_receive | Packet to playback queue | Reject malformed sizes or a full write that does not fit |
| pcm_render | Playback queue to 48 stereo frames | Return the number of real frames and zero-fill any missing tail |
| pcm_record | Up to 48 mono frames to capture queue | Reject the entire block on overflow |
| pcm_transmit | Capture queue to packet | Reject malformed sizes and fill any missing samples with zero |

All buffers must have the requested length. Zero-length input is invalid here. The transport must handle empty service intervals separately. The dropped and silent counters count frames modulo 2³². Only valid writes rejected for lack of space increase the dropped count.

## Validation

Run `./tools/check.sh`, then `build/host/pcm_test 1800` for 30 minutes of simulated PCM or `build/host/pcm_test 86400` for one simulated day. The test runs as fast as the CPU allows and checks all three channels sample by sample. Each pair of service slots carries twelve frames split as 5+7, 6+6 or 7+5. The queues must return to zero after every block. This balanced workload deliberately has no long-term clock difference.

A separate negative control starts both queues at 24 frames and changes the host transfer count by one frame per 10,000 frames (±100 ppm). At 48,000 frames/s this costs 4.8 frames of margin per second. The 25th correction occurs at block 5,209. With a faster host, a seven-frame playback write is rejected and one capture sample is silent. With a slower host, one playback frame is silent and the next 48-frame capture write is rejected. These exact boundaries depend on the simulated service order.

Any proposed rate feedback or adaptive scheduling should be compared with this control under the same offsets and retain a bounded fill level without loss. Testing the physical USB host and codec clocks remains necessary.

2026-12-16 local run with Clang ASan and UBSan passed 86,400 simulated seconds, 4,147,200,000 frames in each direction. Wall time was 236.639 seconds. ARM GCC reported 342 bytes of object code at -Os. The largest compiler-reported function stack frame was 24 bytes. The caller separately owns both queues and all input/output buffers.

## Following a synthetic sample clock

The second experiment drives the codec clock at a fixed offset from 8,000 service slots per second. A simulated sample counter reports the number of frames in the last 128 slots (16 ms). The host model spreads that count over the next 128 slots, accumulating the integer division remainder. Both directions follow this same schedule. The accumulator starts at six frames per slot. Counts outside 766–770 are rejected without changing the estimate. The experiment assumes consecutive windows with precise sampling and starts the 32-bit frame counter close to wrap.

The initial playback queue holds 16 frames and the capture queue 72 frames. Every 257th callback is deferred by one slot and delivered in order before the next one. The codec consumes and produces 48 frames at a time. This differs from the fixed 24-frame initial margin of the first experiment. The following comparison holds all inputs except the rate adjustment constant.

Run `build/host/cadence_test 86400` after `./tools/check.sh`. Each offset gets its own simulated day. The local Clang ASan/UBSan run on 2026-12-16 took 705.85 seconds for four days. All adjusted cases passed without dropped or silent frames. The fixed schedule used six frames per slot.

| Codec offset | Fixed schedule first failed slot | Adjusted playback fill | Adjusted capture fill |
|---|---:|---:|---:|
| +100 ppm | 20,046 | 9–69 | 19–79 |
| −100 ppm | 40,005 | 10–70 | 18–78 |
| +1000 ppm | 3,005 | 8–69 | 19–80 |
| −1000 ppm | 4,005 | 10–70 | 18–78 |

This test checks queue levels with zero-valued samples. The separate PCM test checks sample identity. Adapting real hardware requires a trustworthy frame count with sub-block precision, measurement timing, missed-window recovery and a transport that can follow the requested rate. The model assumes the simulated host follows exactly. It does not implement a USB feedback endpoint or establish host compatibility.

## Two-buffer T1 test

On 2026-12-16 the [RAM probe](../../platform/bes3005/dma_pcm.c) called
`pcm_receive` with eight synthetic packets of six silent stereo frames
per block. It omitted the last packet of block nine. The first two
blocks were prepared before starting DMA. Each later refill ran while
DMA read the other slot. Each slot holds 48 frames, or 192 bytes.

Two runs on one T1 each reported 762 input frames, six frames filled
with silence and zero drops. The final queue was empty at head 90.
The observed final source was 0x20006bfa. Both guard pairs and zero
buffers passed independent readback. The host test in
[pcm_test.c](../../tests/pcm_test.c) uses numbered left samples and their
negatives on the right. It checks that only frames 43 through 48 of
block nine are silent and that the next block resumes in order.

Zero data on the T1 cannot identify physical channel order or distinguish
the substituted samples. This test uses a finite chain and synthetic
packets. The [USB rate test](codec.md#rate-relative-to-usb) is separate.

## T1 playback channel order

On 2026-12-17, a listener identified the right transducer first and the
left second on one T1. Two separate RAM runs played the same three-second
440 Hz tone with the other channel silent.

| PCM16 slot | Bits in the packed word | Physical side | Test order |
| --- | --- | --- | --- |
| 0 | 15–0 | Left | Second |
| 1 | 31–16 | Right | First |

This agrees with the left then right field order in [struct stereo](../../core/pcm.h).
Keep this order for playback. Simultaneous stereo from a USB host remains
to be verified on hardware.
