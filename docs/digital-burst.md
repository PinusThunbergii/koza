# Digital playback burst

The optional ARM target `dma_burst_bytes` uses the DMA-10 transport with a
fixed test signal in the first PCM16 slot. At 48 kHz it spans 128 periods
of 48 stereo frames. The peak is 128 PCM units (about −48.16 dBFS).
Eight silent periods at each end surround a tone with a 16-step envelope.
The second slot contains zeros. Physical channel order remains unverified.

The image selects no analog channels. It has no USB input, gain adjustment,
power control or unmute command. Its 127 linked descriptors alternate
between two guarded buffers. Only the launch fixture may supply the cleared
memory region required by this image.

## Verification

From the project root with ARM GCC, CMake, Ninja and Unicorn 2.1.4 available

```sh
./tools/check.sh
python3 -B sim/burst.py
```

The simulation checks each frame against a sine reference. Busy startup,
DMA error and timeout must leave the digital transport idle.

On one T1 with detached transducers the image reported 128 completions,
6,144 frames, 2,070 timer ticks and one tick maximum refill time. The host
verified descriptor addresses, both guard pairs, trailing silence and the
idle state. The test did not measure sample rate, analog output or sound.
