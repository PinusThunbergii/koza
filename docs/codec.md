# T1 digital audio bring-up

USB Duplex proves a synchronous digital round trip through SRAM. Separate RAM
experiments now transfer silence from SRAM to the digital codec. USB controller DMA and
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
| Three candidate request selector words decode to 0 through 15 in five-bit groups | Later tests verified TX request 1. RX remains open |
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

## Continuous digital TX

One T1, resident full-speed loader through Terminus, 2026-12-16.
Interface evidence comes from bes3005-spec v0.19.0 AUDIO-05 through
AUDIO-08 and DMA-07 through DMA-10. These experiments use zeros only.
They leave the individual output channels off. No analog power, CMU
or flash writes are part of these tests.

The decisive observation was a level change from four to two to zero
with digital offset 0x8c set to 0x150201 and the TX interface running.
With the loader value 0x150200 the same four words remained queued over
512 TIMER0 ticks. Offset 0x40 at either zero or 0x10 produced the same
result. Koza leaves it at zero. DMA completion still leaves queued data.
Wait for empty before shutting down. A stall can leave the previous
remaining count in the channel control field. Reject an unexpected
baseline and reboot the fixture before another test.

Run `./tools/check.sh` for the host tests, ARM build, hashes and Renode.
The physical results below require the separate returning RAM fixture.
CI does not execute these probes on a headset.

| Image in build/arm | Bytes | Physical test |
|---|---:|---|
| dma_silence.bin | 1140 | 64 × 1536 words, 16947 and 16565 TIMER0 ticks |
| dma_sof.bin | 1416 | Same chain with passive USB frame observations |
| dma_tune.bin | 1652 | 64 × 3072 words with one rate update |
| dma_track.bin | 1840 | Same chain with 19 further updates |
| dma_late.bin | 1296 | 64 × 96 words, delayed service twice |
| dma_pcm.bin | 1668 | 16 × 96 halfwords from alternating buffers |

All six require the zero-initialized fixture window from 0x20006000
through 0x20006bff with the return adapter directly after code.
Do not flash. Reports for silence, SOF and late start at 0x20006700,
for tune and track at 0x20006780 and for PCM at 0x200066e0. A successful
[zero chain](../platform/bes3005/dma_silence.c) returns 0x4b53494c.
The fixture separately checks timings, descriptor contents, zero source,
restored registers and return to high-speed stock USB audio. The minimum
observed fill was three on the two baseline runs. Polling cannot exclude
briefer underruns.

### Rate relative to USB

Read the frame number from the existing full-speed controller. Check
consecutive increments modulo 2048 across each window. At both ends
subtract the remaining DMA count and queued words from the total through
the active block. Reject a sample racing block completion. The reads are
sequential and carry endpoint uncertainty. Three uncorrected measurements
gave 94872, 93618 and 93730 words per 1000 intervals. TIMER0 advanced
15988 ticks in each window. The physical clock source remains unknown.

The target of 96000 words assumes two transfers per stereo frame at
48 kHz. A one-second measurement at unity sets the Q2.30 multiplier
to 96000 divided by the observed count. Wait ten USB intervals and measure
another second. The tracking variant corrects cumulative error every
50 intervals relative to that initial multiplier. It rejects corrections
over 48 words or outside the tested multiplier range. The
[host test](../tests/tx_rate_test.c) checks the [integer calculation](../core/tx_rate.h)
against 64-bit division for all 8001 accepted counts and models 201 biases.

| Strategy | First window | Second window | Final error in words |
|---|---:|---:|---:|
| Single update | 92724 | 96090 | +90 |
| Single update | 93768 | 95980 | −20 |
| Single update | 93744 | 96006 | +6 |
| Tracking | 94870 | 95992 | −8 |
| Tracking | 94378 | 95992 | −8 |
| Tracking | 94072 | 95992 | −8 |
| Tracking | 93772 | 96000 | 0 |
| Tracking | 93744 | 96000 | 0 |

One of three single updates and five of five tracking runs met the
experimental final tolerance of eight words. Intermediate error reached
ten words in one tracking run. Separate sessions and short windows limit
the comparison. This does not demonstrate long-term lock, resampling
quality, a physical 48 kHz clock or delivery of USB audio payloads.

### Service delays and buffer ownership

After blocks 8 and 32, the late probe paused polling for 56 and 88 ticks.
Both physical runs observed 58 completion flags for 64 blocks. Unique
links identified 11 and 37 completed blocks on resumption, accounting
for two and four missed events. A two-node ring cannot identify complete
laps this way. The delayed test uses immutable data throughout.

The [PCM probe](../platform/bes3005/dma_pcm.c) uses 15 descriptors after
the first block. Sources alternate between 0x20006a74 and 0x20006b3c.
After each handoff it checks the current link and source before and
after refilling the inactive slot. Two calls returned 0x4b50434d in
263 ticks each. The largest observed refill interval was one tick.
See [PCM queue validation](pcm.md#two-buffer-t1-test) for the input
and exact limits of this result.

## Next measurements

1. Extend the [three-second USB OUT test](usb.md#usb-out-to-digital-tx)
   to longer windows and repeated stream starts. Keep analog paths off.
   Track fill, rate corrections, deadline misses and dropouts. Establish
   RX independently.
2. Verify channel order and bit alignment with distinguishable data and
   a suitable digital observation point. Identify the sample clock source.
3. Establish calibration ownership, hardware mute and PMU sequencing.
   Measure idle DC and startup and shutdown transients on a dummy load
   before listening.

See [analog output preparation](output.md) for the calibration check, bench prerequisites and waveform analysis.
