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
| Digital offsets 0x00, 0x14 and 0x18 read 0, 0 and 0x10 | No FIFO data was read. Later TX tests established 0x10 as the empty reading |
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

## Linked DMA and digital FIFO

The following physical results use one T1 on 2026-12-16, as recorded in
bes3005-spec v0.15.1 DMA-04 through DMA-06 and AUDIO-03. The build produces
three more callable tests in build/arm. Use only the matching external lab
fixture with exclusive ownership of 0x20006000 through 0x20006bff. The
return adapter follows the code. Reports begin at 0x20006700. The link
nodes use the [four-word PL080 order](https://github.com/torvalds/linux/blob/master/drivers/dma/amba-pl08x.c).
These tests require physical DMA. CI compiles and hashes them without
executing them on a device. Never flash these binaries.

| Test | Size | Physical observation |
|---|---|---|
| dma_pair.bin | 808 bytes | A then B, 48 distinct stereo words per block, both guards intact |
| dma_ring.bin | 912 bytes | Twice, 64 observed link changes and 64 raw completion observations before breaking the loop |
| dma_fifo.bin | 776 bytes | Twice, a finite chain of one then two zero words entered the digital TX FIFO |

[The RAM pair and ring](../platform/bes3005/dma_pair.c) share two source
blocks and two destination blocks. In the ring build the CPU disconnects
B's successor with one aligned write. It waits for channel idle, checks
the final B addresses, null link, completion, error state and all samples.
Only after stopping does the CPU replace the first A sample with a marker.
The marker survived 16 TIMER0 ticks and independent host readback.
The return code 0x4b504149 covers the device checks. The external fixture
also compares both reported counts against 64. Polling can miss whole
laps and multiple completions can share one flag. This test cannot prove
lossless interrupt delivery or safe live refilling of the inactive half.

[The FIFO test](../platform/bes3005/dma_fifo.c) uses channel 0, destination
request 1 and a fixed destination. The initial 0x10 status reached 0x13,
the second source was selected, the link was zero and no DMA error was
reported. The measured flush pulse 0x02 then zero restored 0x10. A separate
control with 0x04 left the count at 0x13. The return code 0x4b465458
requires the measured initial state to be restored. No DAC or analog
power controls are enabled. Three queued words do not establish the FIFO
capacity, PCM format or consumption rate.

## TX request thresholds

On one T1, bes3005-spec v0.16.0 AUDIO-04 reports the following split
of eight zero words across two fills separated by a FIFO flush.

| Offset 0x08 | Before flush | After restart |
|---|---:|---:|
| 0x44 | 4 | 4 |
| 0x24 | 6 | 2 |
| 0x14 | 7 | 1 |
| 0x42 | 4 | 4 |

The level stayed unchanged between observations with interface 0x21
over 32 TIMER0 ticks and 0x29 over 160 ticks. Seven queued words give
a lower bound on capacity. The sample clock remains unverified.

[The pressure test](../platform/bes3005/dma_pressure.c) uses the same RAM
fixture and interface 0x21. CI builds and hashes dma_pressure.bin (848
bytes). On 2026-12-16 two physical calls each returned 0x4b505258 after
2204 TIMER0 ticks. One DMA operation supplied 256 fixed zero words across
63 fills. The first three held 4, 6 and 7 words, followed by 59 fills of
four and a final three. Only the last fill signalled completion. Each
flush discards the words, so elapsed time measures the test loop.
Both calls restored the loader baseline and stock USB audio returned.

## Next measurements

1. Verify autonomous TX consumption without flushing. Measure intervals
   for multiple word counts. Establish RX independently. Keep analog
   outputs disabled.
2. Verify packing, sample clock and active-buffer ownership. Use sequence
   numbers and delayed service tests to detect missed deadlines before
   joining a live DMA ring to USB.
3. Establish calibration ownership, hardware mute and PMU sequencing.
   Measure idle DC and startup and shutdown transients on a dummy load
   before listening.
