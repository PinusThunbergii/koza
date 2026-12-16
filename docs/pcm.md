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
