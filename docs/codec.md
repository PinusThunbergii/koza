# T1 digital audio bring-up

USB Duplex proves a synchronous digital round trip through SRAM. The next
boundary is the transfer between SRAM and the codec. USB controller DMA and
the separate channel controller have different registers and ownership.

## Evidence

The [BES3001-SP family brief](https://www.bestechnic.com/en/Uploads/keditor/file/20241011/20241011133446_93706.pdf)
shows a digital codec, ADC and two DACs. Its block diagram supplies no T1
power sequence. The board evidence below is from bes3005-spec v0.14.1
AUDIO-02 and DMA-01 through DMA-03. A single T1 ran the resident loader
through a Terminus hub on 2026-12-16.

| Observation | Limit |
|---|---|
| CMU offset 0xa4 read 0x202 across three loader entries | No verified PLL frequency, divider, lock indication or sample clock |
| Three candidate request selector words decode to 0 through 15 in five-bit groups | Codec request sources and direction remain unverified |
| Digital offsets 0x00, 0x14 and 0x18 read 0, 0 and 0x10 | No FIFO data was read. The meaning of the last value remains open |
| Channel controller enabled mask 0xc0, all eight configuration words zero | Leave channels 6 and 7 untouched. Only channel 0 has been exercised |

A returning observer took 256 snapshots about 1 ms apart. None of the 12
sampled words changed. This says nothing about transients between samples
or about operation under the stock audio firmware.

## Fixed DMA check

Run `./tools/check.sh` to build [dma_probe.bin](../platform/bes3005/dma_probe.c)
and its hash in build/reports/images.sha256. CI builds the probe. Renode
does not emulate this transfer. Execution requires the external T1 fixture,
exclusive ownership of the tested RAM and channel, and loader context
restoration. Never flash this image or use it as a reset vector.

The callable code starts at 0x20006000. The fixture owns the window through
0x200066ff. Source and destination start at 0x20006404 and 0x20006604.
Channel 0 copies 48 words, the storage for 1 ms of 48 kHz stereo PCM16.
A [PL080 field layout](https://github.com/torvalds/linux/blob/master/include/linux/amba/pl080.h)
informed the test. No broader controller compatibility is assumed.

The probe validates the loader baseline, uses a fixed length and accepts
only that count or zero in the pre-enable readback. It checks the raw
completion and error flags, final addresses, source, destination and
guards. All waits are bounded. The low byte of a successful 0x4b444d00
result reports the count readback. Results 1–6 mean baseline mismatch,
configuration mismatch, incomplete transfer, channel still active,
cleanup mismatch or buffer mismatch respectively.

The local 516-byte build had SHA-256
`90cd40cdd4c16b1c73d43981d03d19f099fc4a60e7e78119489e57ee3b7ec0cb`.
Both calls returned 0x4b444d00. The host independently checked each
destination word, both guards and the idle state. Factory playback and
capture nodes returned after each reset. This verifies one-shot RAM copies.
It supplies no evidence of sample pacing or transfer bandwidth.

## Next measurements

1. Alternate two 48-frame buffers in RAM. Verify sequence numbers, boundary
   ownership, missed completion detection and a bounded stop before reuse.
2. Establish peripheral request IDs, FIFO packing, clock source and reset
   polarity independently. Measure the sample cadence against TIMER0 and
   USB frames before selecting a drift correction method.
3. Establish calibration ownership, mute and PMU sequencing. Measure idle
   DC and startup and shutdown transients on a dummy load before listening.
   Keep the analog output disabled during digital experiments.
