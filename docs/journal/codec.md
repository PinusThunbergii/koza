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

Run `./tools/check.sh` to build dma_probe.bin (`platform/bes3005/dma_probe.c` at tag `lab-2026-12-18`)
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

The RAM pair and ring (`platform/bes3005/dma_pair.c` at tag `lab-2026-12-18`) share two source
blocks and two destination blocks. In the ring build the CPU disconnects
B's successor with one aligned write. It waits for channel idle, checks
the final B addresses, null link, completion, error state and all samples.
Only after stopping does the CPU replace the first A sample with a marker.
The marker survived 16 TIMER0 ticks and independent host readback.
The return code 0x4b504149 covers the device checks. The external fixture
also compares both reported counts against 64. Polling can miss whole
laps and multiple completions can share one flag. This test cannot prove
lossless interrupt delivery or safe live refilling of the inactive half.

The FIFO test (`platform/bes3005/dma_fifo.c` at tag `lab-2026-12-18`) uses channel 0, destination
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

The pressure test (`platform/bes3005/dma_pressure.c` at tag `lab-2026-12-18`) uses the same RAM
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
| dma_track441.bin | 1844 | 44.1 kHz target with 19 updates |
| dma_late.bin | 1296 | 64 × 96 words, delayed service twice |
| dma_pcm.bin | 1668 | 16 × 96 halfwords from alternating buffers |

All seven require the zero-initialized fixture window from 0x20006000
through 0x20006bff with the return adapter directly after code.
Do not flash. Reports for silence, SOF and late start at 0x20006700,
for tune and track at 0x20006780 and for PCM at 0x200066e0. A successful
[zero chain](../../platform/bes3005/dma_silence.c) returns 0x4b53494c.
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
[host test](../../tests/tx_rate_test.c) checks the [integer calculation](../../core/tx_rate.h)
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

### Hardware TX rate tracking at 44.1 and 48 kHz

Each RAM run used stereo zeros and disabled analog channels. The first
1,000 USB intervals measured consumption at unity. After a ten-interval
settling gap the next 1,000 intervals measured the selected ratio.
Fixed ratios assumed 46,875 frames/s at unity. Tracking calibrated against
the first window of each run and corrected cumulative error every 50 ms.
The target per update is 4,410 or 4,800 words, two words per stereo frame.

| Target | Mode | Unity words | Test words | Final error in frames |
| --- | --- | ---: | ---: | ---: |
| 44.1 kHz | Fixed | 92,926 | 87,514 | −343 |
| 44.1 kHz | Tracking | 92,718 | 88,208 | +4 |
| 48 kHz | Fixed | 92,720 | 95,036 | −482 |
| 48 kHz | Tracking | 92,720 | 96,006 | +3 |

All four runs completed 64 blocks and returned to stock audio. The
44.1 kHz result reached the eight-word acceptance limit. These are
single observations with different starting rates. The test uses USB
for timing only. The live duplex image retains software interpolation
until capture and long-duration playback are verified together.

### Service delays and buffer ownership

After blocks 8 and 32, the late probe paused polling for 56 and 88 ticks.
Both physical runs observed 58 completion flags for 64 blocks. Unique
links identified 11 and 37 completed blocks on resumption, accounting
for two and four missed events. A two-node ring cannot identify complete
laps this way. The delayed test uses immutable data throughout.

The [PCM probe](../../platform/bes3005/dma_pcm.c) uses 15 descriptors after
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

## Microphone input bring-up

On 17 December two T1 RAM trials isolated a change of digital status
at offset 0x18 from 0x10 to 0x20. With offset 0x80 at 0x087d, the
transition of interface control from 1 to 5 alone was sufficient.
Returning through 1 to 0 and clearing the FIFO left status at 0x20.
Both trials failed the original shutdown check. Both returned to USB
audio after reboot. Neither trial measured microphone samples.
A later DMA experiment was interrupted by a host loading error before
a report could be obtained. Clean RX shutdown is still open.

The optional `KOZA_USB_CAPTURE` build uses the existing 48 kHz PCM16
mono IN endpoint for [completed blocks](../../platform/bes3005/usb/capture.h).
The polling owner copies 48 samples per submission. The queue holds three
blocks, rejects submissions when closed or full and sends zeros on
starvation. Closing capture discards pending blocks. Closing playback
leaves capture running. This build discards stereo OUT data and excludes
bridge diagnostics from IN. It has no ADC producer attached yet.

The host USB model in `tools/check-usb.sh` injects 1,000 synthetic blocks
while sending different data to stereo OUT. It verifies every mono sample,
ownership after submission, overflow and interface closure. This test also
compiles the handoff for Cortex-M4. Hardware capture, clock agreement,
sample packing and concurrent playback remain unverified.

### Digital RX timing on T1

After physical reconnection on 17 December, two trials with interface
control 0x13 moved zero words. In the trial with preliminary reset,
DMA was disabled with 64 words remaining. Two separate interface tests
found that selecting 0x09 before or after 0x05 did not restore offset
0x18 to 0x10. The tested reset pulses also left 0x20.

At 0x17 a single bounded FIFO-to-memory transfer replaced all 96 sentinel
words with zeros. The remaining count reached 48 after 15 TIMER0 ticks.
Completion was observed at 32 ticks (about 2 ms nominal). Both guards
survived. Control and configuration returned to zero. Digital status at
0x18 still read 0x20, so shutdown failed the original acceptance check.
Stock USB audio returned after each reboot. No analog input was enabled.
The word rate alone cannot establish sample packing, microphone routing
or sustained operation across descriptors.

### FIFO behavior after RX selection

Five additional T1 RAM trials on 17 December distinguished queue activity
from restoration of the initial register value. With analog channels off,
two zero writes advanced status from 0x20 to 0x22. A TX flush restored
0x20. In another trial four zero writes reached 0x24. Digital consumption
returned the reading to 0x20 within 32 TIMER0 ticks before any flush.
Reselecting the interface and pulsing digital reset did not recover 0x10.

A separate trial stopped and restarted RX DMA in the same RAM session.
The second start required status 0x20 with the other idle checks intact.
Each transfer replaced 96 sentinel words with zeros in 32 ticks. Both
guards survived and the channel control and configuration returned to zero.
All five trials failed the strict final 0x10 check. Stock USB audio returned
after each reboot. The normal playback baseline remains unchanged.
Simultaneous duplex, TX after actual RX DMA, and microphone samples remain
unverified. These trials do not establish FIFO capacity or a general mask
for the status register.

### TX before and after RX DMA on the same T1

In a subsequent single RAM session, the digital transmitter consumed
four zero words both before and after a 96-word RX transfer. Each observation
was taken after 32 TIMER0 ticks, before flushing. The first prefill rose
from 0x10 to 0x14 and returned to 0x10. After RX it rose from 0x20 to 0x24
and returned to 0x20. RX replaced all 96 sentinels with zeros, preserved
both guards and left the DMA channel disabled with zero control and
configuration. The strict original 0x10 shutdown check still failed.
Stock USB audio returned after reboot.

This establishes sequential digital operation under two observed idle
readings. It does not establish simultaneous duplex, FIFO capacity or
microphone audio. The analog input and output channels stayed disabled.

### Microphone supply observation

One bounded T1 trial on 17 December 2026 confirmed the requested supply
register values during activation and after shutdown. Shutdown succeeded
on the first attempt. Its two register readings differed from the loader
baseline. After stock USB audio returned, a separate read-only loader
session found both original readings twice. Neither session recorded audio.
The ADC, output channels and test DMA channel remained disabled.

This is register evidence only. The voltage, settling time, microphone
signal and combined capture path remain unverified. A separate CPU model
exercised 63 fault cases. A persistent failure to accept shutdown commands
can be detected but hardware recovery under that fault has not been shown.

### Combined microphone path in simulation

A CPU model ran six separate 96-word ADC transfers in one simulated
microphone power interval with playback disabled. The host reader
validated aggregate counters for zero input and a varying synthetic
pattern. It read no sample memory. The model exercised 447 fault cases,
including missing transactions, lost replies, incomplete DMA and
acknowledged writes with no register change. Persistent failure to turn
off an input or supply left state changed and returned an error.

These checks cover control flow and report handling. Actual microphone
response, sample packing, continuous streaming and duplex remain open.

### First combined microphone test on T1

On 17 December 2026 a single hardware power interval included six ADC
starts. DMA replaced all 96 markers per start and finished each block
in 32 TIMER0 ticks. All 576 words were zero, matching the earlier digital
control. The microphone signal remains unconfirmed. Playback stayed
disabled. No samples were sent to the host.

The input and supply shutdown checks passed on the first attempt.
DMA control and configuration returned to zero. The empty FIFO reading
remained 0x20 instead of the initial 0x10 before reboot. Stock USB audio,
ALSA and endpoint zero responded after reboot.

Each block covered only the beginning of ADC operation. Compare early
and late blocks with the ADC running continuously before attributing
the zero readings to the input path.

### Continuous receive and idle input gain

One T1 run on 17 December 2026 kept the ADC running for a single
2,880-word DMA transfer. Half the words remained at 484 TIMER0 ticks.
Completion took 970 ticks (about 61 ms at nominal timer frequency).
All six consecutive 480-word regions contained only zeros. All markers
were replaced. DMA stopped and stock USB audio returned.

A separate read-only loader session found a zero digital input gain
field twice while the ADC was idle. Stock audio returned again.
Neither capture probe explicitly set input gain. The active coefficient
remains unknown. Compare zero and nonzero input gain under otherwise
identical conditions before drawing conclusions about the microphone.

### First varying ADC data on T1

On 17 December 2026 a single receive interval at nominal −20 dB input
gain yielded 2,870 nonzero words out of 2,880. The earlier interval
without explicit gain programming yielded zero. Both transfers took
970 TIMER0 ticks. The active gain field read 409 at both ends of the
transfer. The original register value was restored on the first attempt.
Playback stayed disabled. The host received aggregate statistics only.
DMA stopped and stock USB audio returned after reboot.

The low 16 bits interpreted as signed integers had a peak-to-peak range
of 13,057 in the first 480 words and 128 in the last 480. This could
reflect a startup transient. Sample packing and acoustic response remain
unconfirmed. Compare background, an external sound and background again
after settling, with the ADC running throughout.

### Voice response on T1

On 17 December 2026 one T1 completed 150 consecutive DMA blocks of
1,920 words in a single ADC run at nominal −20 dB input gain. Playback
stayed disabled. The LED cued quiet, speech and quiet for 50 blocks each.
Only statistics and register readings went to the host.

Treating the low 20 bits as signed, the mean block peak-to-peak range
over the central 30 blocks rose from 59.5 during initial quiet to 8,175.7
during speech. The operator finished speaking after the LED turned red
again. The range remained elevated early in that final phase and fell
to 74.1 in its fourth ten-block interval. This supports a voice response
on this unit. The 137-fold ratio describes range, not calibrated SPL or
signal-to-noise ratio. Speech quality and exact sample rate remain open.

Input gain was restored and DMA stopped. Stock USB audio returned.
USB Audio IN streaming and simultaneous playback still need testing.

The subsequent [USB Audio IN test](usb.md#t1-microphone-to-linux-on-17-december-2026)
delivered live microphone samples to Linux in a bounded RAM session.

## Concurrent digital DMA on T1

On 17 December 2026 a bounded RAM test ran two independent DMA channels
against the codec FIFO with the analog output closed. After prefill, TX
had 1,532 zero words left. One timer tick into the run, TX had 1,530
words left and RX had 2,879 of 2,880 left. TX completed at tick 264
with 2,115 RX words remaining. RX completed at tick 993. Both completion
flags were set, with no DMA errors. The host verified both channels were
clear after shutdown. Stock USB audio returned.

This confirms digital overlap on one board. Simultaneous live USB
playback and microphone capture remain open.

## Hardware RX rate control

On 18 December 2026 two digital-only T1 runs each completed three
2,880-word DMA transfers. The first run took 777 timer ticks in bypass,
759 with the nominal 48 kHz setting and 825 with the 44.1 kHz setting
for the middle 2,304 words. In a separate run the nominal step took
776 ticks. Increasing it during DMA took 806 ticks and decreasing it
took 745. The local timer gives relative rates within each run.
Absolute USB rates and microphone fidelity require separate checks.

The optional 48 kHz path uses `KOZA_USB_CAPTURE_HW_RATE`. The board
starts at 125/128 in Q30. At each DMA boundary the USB poller measures
the unread packet count relative to two completed blocks. Excess data
raises the source step to slow production. A deficit lowers it.
The correction saturates at 26 packets in either direction. The board
owns register checks, fault latching and shutdown. USB receives the
upper 16 bits of each signed 20-bit sample without another interpolation
stage. Enabling software tracking at the same time fails compilation.

The host test models four source rates for 60 seconds each and checks
packet continuity and PCM values. The default software path stays enabled
in the existing tracked builds.

A closed-output T1 duplex run on 18 December 2026 exercised hardware RX
alongside software TX. Over 8,000 USB IN intervals, capture took 81 ms
to prime and supplied 7,919 packets without starvation or overruns.
RX advanced 199 DMA blocks and TX advanced 194. All 145 complete playback
blocks passed verification. The host received counters only. Stock audio
and ALSA returned. This run did not measure microphone fidelity, the
number of RX step changes or long-term drift.

## Hardware duplex at 48 kHz

The closed-output T1 fixture also ran with both hardware rate converters
on 18 December 2026. The TX controller in `core/tx_rate.h` compares
queued stereo frames with the initial DMA lead every 1,920 input frames.
It raises consumption when the queue grows and limits the trim to
approximately three percentage points around the nominal ratio.
A single polling owner applies the requests and verifies both settings.
After removing the start marker, each input frame reaches the DMA buffer
once. The existing audible profile still uses software interpolation.

| ALSA window | RX / TX block advances | IN startup | IN supplied | TX payload blocks verified | TX updates |
|---|---|---|---|---|---|
| 8.0022 s | 200 / 200 | 106 ms | 7,894 | 150 / 150 | 110 |
| 60.0029 s | 1,500 / 1,499 | 80 ms | 59,920 | 1,450 / 1,450 | 737 |

Neither trial reported capture starvation after startup or overruns.
The minute trial carried 58 seconds of test PCM. TX lead ranged from
3,372 to 3,572 frames. Block counters resolve 40 ms, so the one-block
difference cannot establish long-term drift. USB IN carried diagnostics
only. Analog fidelity and CPU savings remain unmeasured.

A separate 48 kHz audible fixture used both hardware converters and
streamed microphone PCM for a bounded listening test. ALSA ran for
8.0023 seconds and stock audio returned. The host detected no clipped
microphone samples. The listener reported clean music playback and
remained silent during the test. Speech pickup in this profile remains untested.

## Local monitor prototype

The host-tested mixer in `core/transparency.h` takes 48 synchronized
mono samples and an equal number of writable stereo frames at 48 kHz.
It tracks the microphone DC level, ramps gain over 128 samples and
uses equal headroom on both channels. The microphone contribution is
limited to 1,024 PCM16 units. These provisional digital limits do not
establish an acoustic listening level or protect against feedback.
Missing input clears the filter and gain. The USB path uses a 1,920-frame DMA block spanning 40 ms.
Meeting the 5 ms goal requires smaller DMA intervals and a local path
that bypasses the USB playback queue. End-to-end latency is unmeasured.

## T1 listening and rate changes

On 18 December 2026 the 44.1 kHz listening fixture verified 150 playback
blocks in 8.0026 seconds. The listener heard both phrases clearly without
clicks. The return endpoint carried counters only.

In a separate RAM run the firmware selected 44.1, 48 and 44.1 kHz
while both digital DMA channels were running. TX transferred zeros
with the analog output off. Microphone power stayed off. Over three
equal 128-tick intervals TX advanced 350, 380 and 349 stereo frames.
RX advanced 350, 381 and 349 samples. This checks relative rates.

## USB-selected codec rates on T1

With one RAM image and one USB enumeration, ALSA opened both streams
at 44.1, 48 and 44.1 kHz, closing both between rates. The firmware
applied each USB clock selection to both hardware resamplers. In equal
512-tick windows, TX advanced 1,397, 1,521 and 1,401 stereo frames.
RX advanced 1,397, 1,521 and 1,400 samples.

The first run lost loopback integrity during the first stream. After
servicing USB more frequently during DMA cleanup, one repeat matched
all 136,200 frames in the RAM loopback. The codec ran separately with
zero TX data, microphone power off and analog output closed. Playback
across stream reopenings is covered separately below.

## T1 playback across stream reopenings

On 18 December 2026 two RAM runs each played the same 0.9-second phrase
at 44.1, 48 and 44.1 kHz. ALSA closed and reopened both streams between
phrases without re-enumerating Koza. USB OUT fed the DAC. USB IN returned
counters only. Each run verified 144 DMA blocks and reported output
closure after each phrase. The stock device returned after both runs.

At the higher bench gain (about +12 dB), the listener reported normal
playback with very faint static between phrases. The pauses included
both digital silence with the output open and time with the output
closed. The source of the noise is unresolved. These short trials used
fixed nominal steps and do not establish long-term clock stability.

## Silence with the output open and closed

In two rounds of approximately 15 seconds per state, the listener heard
no hiss with the output closed and equally faint, acceptable hiss with
the output open at both bench gains (12 dB apart). TX used a constant
zero source. The ADC stayed active. Only part of the second round had
USB telemetry after a capture-only read failed. This subjective check
does not isolate the electrical source or measure the noise floor.

## Monitor scheduling at 48 kHz

The host prototype in `core/monitor.h` numbers RX and TX blocks from a
common start. Each logical block contains 48 frames (1 ms). After RX
block N completes, the mixer adds the microphone signal to the playback
slot for N + 3. The slot must be one or two blocks ahead of active TX.
The caller must prepare fresh playback or zeroes and publish the slot
before its deadline. Four slots require 768 bytes of stereo PCM16.

A missing microphone buffer, a discontinuous RX index or a target
outside the writable window latches a fault. Discard pending monitor
contributions and align the cursors again before reinitializing.
The board must also handle hardware drift and DMA ownership.

A host test covers 120,000 blocks, index wrap, skipped and repeated
blocks, and a separate impulse at block 5, sample 7. The expected
output is block 8, sample 7, a 144-frame offset in the model. This
excludes converter delays and has not been measured on the T1.

## 100-second duplex tests on T1

On 18 December 2026 two separate RAM images ran simultaneous hardware
RX and TX with independent rate correction. Linux sent stereo PCM16
and received counters only. The microphone was powered and analog
output stayed closed. Each client checked 100,000 diagnostic packets.

| USB rate | ALSA window | IN priming | RX / TX blocks | PCM blocks verified | TX lead in frames | TX step changes |
|---|---:|---:|---:|---:|---:|---:|
| 44.1 kHz | 100.0033 s | 104 ms | 2,297 / 2,297 | 2,250 / 2,250 | 3,077–3,240 | 2,249 |
| 48 kHz | 100.0027 s | 87 ms | 2,500 / 2,500 | 2,450 / 2,450 | 3,631–3,641 | 827 |

The block counts span the first and last diagnostic reports. The PCM
fixture occupies a shorter interval inside this window. Neither run
reported queue starvation after priming or an overrun. At 48 kHz the
OUT counter advanced by 99,997 during the IN window, within the client
boundary tolerance. All scheduled PCM blocks passed the DMA buffer
checksum checks. An earlier attempt encountered a busy ALSA device
before streaming. Both completed runs returned to stock firmware.

The measured playback lead alone exceeds 69 ms. Local monitoring needs
a separate short path. Audible continuity, microphone fidelity and the
30-minute acceptance tests remain separate checks.


## Closed local monitor on T1

A separate RAM fixture connected the mixer to the T1 ADC and DAC DMA
channels at nominal 48 kHz. Each block contained 48 frames. TX started
with three silent blocks, followed by 120 locally mixed blocks and five
silent blocks. The analog output stayed closed. The firmware stopped
the codec and cleared the audio buffers before USB status reporting.

The T1 completed 128 blocks with no reported fault. Of 5,760 mixed
stereo frames, 1,694 were nonzero, with a peak of 16 PCM16 units.
The firmware reported the prepared samples and DMA completion.
No acoustic signal or end-to-end latency was measured. A separate
ARM simulation checked the exact TX samples against a reference.

### Reusing buffers over eight seconds

A second closed-output T1 run completed 8,000 one-millisecond blocks
at nominal 48 kHz. Each DMA chain started with 128 blocks and appended
7,872 more while reusing descriptor storage. Of 383,616 stereo frames
in 7,992 locally mixed blocks, 4,454 were nonzero. The peak was 15
PCM16 units. Both streams reached the end of their finite chains
without a reported fault. The stock USB device returned.

The ARM model verified every mixed block against a synthetic reference.
The board returned aggregate counters only. No controlled speech stimulus
was used. The three-block scheduling offset still needs an independent
end-to-end measurement.

### First local listening trials

The T1 completed one four-second and two 24-second monitor windows
with the drivers on the table. Each window included a 128-frame
gain ramp, with output opening and closing during digital silence.
The firmware stopped the trial on reaching the microphone contribution
limit of 1,024 PCM16 units or detecting a DMA fault in the ARM model.
The limit does not bound analog switching transients.

| Monitor window | Relative amplitude setting | Microphone mix peak before DAC gain | DMA blocks completed |
|---|---:|---:|---:|
| 4 s | 1× | 44 | 8,000 |
| 24 s | 1× | 255 | 28,000 |
| 24 s | 6× | 375 | 28,000 |

The listener could not hear the monitored voice in either 24-second trial.
The 6× setting combined 1.5× digital mixing gain and a 4× DAC coefficient.
These amplitude ratios do not measure perceived loudness. The microphone
stimulus varied between trials. All three runs returned to stock USB mode.

### Local monitor with an audible reference

The next 24-second trial used the same digital mix gain and increased
the DAC coefficient sixfold relative to the preceding run (36× nominal
amplitude relative to the first trial). A 300 ms, 1 kHz reference tone
preceded the monitor window. The listener heard the tone only.

The tone peak was 384 PCM16 units. The microphone contribution peaked
at 385, excluding the tone. All 28,000 DMA blocks completed without a
reported fault. Peak values alone cannot establish sustained speech
level or distinguish acoustic masking from a signal path issue.
Audible voice monitoring remains unconfirmed.

### Delayed speech diagnostic

The bench-only helper in `core/echo_probe.h` separates the sound of
speaking from the sound of the drivers. Each round captures 1.5 s of
the limited microphone contribution while rendering silence. It then
plays that phrase over 1.5 s while discarding new input. The firmware
clears each phrase slot during replay and wipes the entire buffer at
shutdown, including on failure.

The temporary 24,000-byte phrase buffer holds mono PCM16 at 8 kHz.
A six-frame average and sample repetition trade bandwidth for storage.
Ten-millisecond tapers reduce clicks at both boundaries. This diagnostic
cannot measure live latency or full-band audio quality.

The host calculates replay RMS in PCM16 units from the sum of squares
over 72,000 frames, counting one of the identical stereo channels.
The board divides each sum by 64 before sending it. The host divides
the reported value by 1,125 and takes the square root. No voice samples
are transmitted over USB.

One T1 bench run at the same nominal ×36 setting as the live test
completed all eight rounds and returned to stock audio. Replay peak
was 317. RMS across successive 1.5 s windows including pauses was
3.046, 0.030, 7.717, 5.478, 10.594, 8.758, 49.602 and 47.706.
The 300 ms reference tone including ramps has a calculated RMS of
259.3. These digital levels cannot establish acoustic loudness or
the level during speech alone.

The listener reported a metallic rattle just above background during
green playback. Speech intelligibility remains unconfirmed. Repeating
samples can introduce audible spectral images. For example, averaging
groups of six and repeating each average six times on a synthetic
3 kHz sine at 48 kHz produces a 5 kHz component only 4.3 dB below
the 3 kHz component (PCM16 input peak 384, steady state). This is a
possible contributor specific to the echo diagnostic. Live monitoring
bypasses this conversion. Compare with a shorter full-rate replay at
unchanged gain before attributing the rattle to the microphone.

### Full-rate echo comparison

The separate bench helper in `core/echo48.h` retains the last 250 ms
of a 1.5 s red prompt. Sustain a vowel through the transition to green.
The same 12,000 mono samples play three times at 48 kHz, each followed
by 250 ms of silence. Each copy has 10 ms edge tapers. The last copy
clears the sample slots as it plays. Clear the entire state on exit or
error. The shorter recording and repeated playback also change the
listening conditions compared with the 8 kHz probe.

For this profile only, calculate RMS over 36,000 rendered frames per
round, excluding the three gaps and including the tapers. Divide the
reported energy by 562.5 before taking the square root.

Use unity replay gain first. Optional normalization selects one fixed
gain for the complete clip from its untapered RMS and peak. The RMS
target is 128 PCM16 units, with a maximum gain of six and a peak cap
of 384. Clips below RMS 8 receive no boost. These are experimental
digital thresholds. Neither the normalization nor the delay applies
to live transparency.

On T1 the first unity replay run completed eight rounds and returned
to stock audio. Peak was 84 and the highest round RMS was 21.153,
about one twelfth of the reference tone RMS. The listener found the
replay too quiet to judge whether the metallic sound persisted.

With normalization enabled, a second T1 run completed all eight rounds
and returned to stock audio. Peak reached 383 against a ceiling of 384.
The highest round RMS was 98.407. The two runs used different live
inputs, so the ratio of their maxima does not measure applied gain.

The listener could distinguish a reasonably clean sustained vowel at
48 kHz with normalization. It was still very quiet, subjectively two to
four times quieter than the earlier music trial. The comparison does
not isolate the cause of the previous rattle or demonstrate live
transparency.

### Comparing three replay levels

In `ECHO48_COMPARE` the first copy uses the same normalization and
tapers as above. The second and third scale those exact samples by 1.5
and 2, rounding toward zero. The three digital peaks cannot exceed 384,
576 and 768. This changes only the diagnostic replay. The DAC setting
stays fixed and the microphone cannot feed the output during capture.

Read the energy at the end of each 250 ms copy before the next one
resets it. For the comparison report, multiply each reported value by
16,384, divide by 12,000 and take the square root to estimate RMS in
PCM16 units. The final copy has four times the first copy's energy
before reporting precision is reduced. After truncation its reported
value can exceed four times the first by up to three units.

The first T1 comparison completed eight rounds. All 24 energy reports
matched the expected scaling within integer rounding. The loudest set
had RMS values of 117.726, 176.397 and 235.461 with a maximum peak of
768. The listener found even the last replay quiet. Rounds five and
eight were below the reporting resolution. Stock audio returned.

A second T1 run used the DAC setting from the music trial. The nominal
amplitudes relative to the original normalized echo were 2×, 3× and 4×.
The loudest set measured 1,238, 1,855 and 2,476 PCM16 RMS at the TX
buffer, including the new output scaling. Peak reached 9,192 against
a cap of 9,216. All 24 reports passed and stock audio returned. The
listener found 4× acceptable and expressed a preference for trying 6×.

### Preferred delayed replay level

In the 4× → 6× → 4× comparison the first and last copies matched
sample for sample in ARM simulation. The middle copy adds about 3.5 dB.
The board applies factors of 24, 24 and 12 to the three tapered copies
after energy measurement. Apply those factors to the RMS estimates
above. Truncation can make the two outer estimates differ slightly.

T1 completed eight rounds and returned to stock audio. The loudest
round measured 2,386 → 3,575 → 2,386 PCM16 RMS. The overall digital
peak was 13,776 against a cap of 13,824. All 24 energy reports passed.
The listener preferred the 6× middle copy and described it as clean.
This preference applies to delayed playback with the drivers on the
desk. The test separates capture and playback, so it cannot assess
feedback in live monitoring or establish a level for earphone use.

### Predicting monitor levels in 1 ms blocks

The 250 ms echo can inspect a whole vowel before choosing the gain.
A live path must decide much sooner. The bench helper in
`core/monitor_level.h` processes each completed block of 48 microphone
samples in place. It stores gain and a timer across calls. It neither
queues an extra block nor changes the three-block scheduling offset.
Actual acoustic latency remains unmeasured.

Use the isolated microphone contribution at the same mixer setting as
the echo probe. Both use `core/monitor_gain.h` to select the largest
Q8 gain within the RMS and peak limits. The prediction applies the
same final scaling and truncation as the preferred middle echo.
For each block the maximum predicted RMS is 4,608 PCM16 units and the
peak ceiling is 13,824. Stereo disagreement or input magnitude at least
1,024 latches a fault and clears the block. Reset before starting over.

Gain reduction applies to the whole current block. Increases are
interpolated over its samples and limited to 1/16 per millisecond.
When a block drops below RMS 8, the previous boost can persist for up
to 10 ms to avoid treating a low-frequency zero crossing as silence.
The hold never overrides the peak ceiling. A quiet block with 48 samples
cannot have a magnitude greater than 55, even if all its energy occurs
in a single sample.

In host simulation a 150 Hz sine with peak 25 at the helper input gave
about 3,441 RMS after settling. The same test at 1 kHz gave 3,832.
A low-frequency crest can fill a whole millisecond, so the per-block
RMS bound can attenuate it more than the 250 ms echo would.
A separate ARM simulation checked zero TX, a closed analog output,
aggregate levels and cleanup on errors. The predictor's output is
discarded after measurement. It provides no acoustic feedback control.

### Closed-output monitor level trials on T1

In both trials T1 calculated the microphone contribution and erased it
before submitting zeros to TX. The analog output remained closed. USB
reported only summary statistics after shutdown. The first eight-second
run completed but the listener missed the timing cue. Use the second
run for the speech comparison.

The second run completed 28,000 DMA blocks without a reported fault.
It measured 24 consecutive one-second windows starting two seconds into
the run. The first six were below the reporting resolution of 18.7
PCM16 RMS. All 12 green windows had measurable energy, with a combined
predicted RMS of 1,827 and maximum one-second RMS of 2,580. The first
second after green measured 604 and the last five fell below resolution.
The overall predicted peak was 9,792 against a bound of 13,824. Stock
audio returned after both trials.

These measurements show that the board can calculate the level on
schedule. The one-second windows include pauses and use different
speech from the echo trial. Their RMS values cannot calibrate perceived
loudness. Before increasing live gain, measure how much playback reaches
the microphone with the return path disabled.

### Bounded live monitor trial

The live bench profile skips the separate acoustic coupling measurement.
It uses the isolated microphone path at 48 kHz and the same block gain
calculation as the closed trial. Its output is half the digital amplitude
of the prediction at the same input, with 20 ms fades at both edges.
The per-sample peak limit is 6,912 and each 1 ms block has an RMS
ceiling of 2,304 in PCM16 units. These limits do not establish acoustic
volume or a stable loop gain. Keep the drivers off the ears and away
from the microphone during the trial.

The board opens the analog gate on silence at 7.5 s. Blue at 5 s gives
three seconds of warning. Green marks the 12 s microphone window from
8 to 20 s. The last live block reaches TX three blocks later, before
the gate closes at 20.5 s. The remaining DMA blocks carry zeros.
The board sends only aggregate counters after shutdown.

The guard in `core/monitor_live.h` latches a stop on malformed input,
a level violation, 50 consecutive blocks at or above RMS 2,000 or 24
consecutive tone-like blocks at or above RMS 500. The tone check fits
a single sine to each block using adjacent samples. It can stop on
external sounds and miss feedback that changes frequency or level.
It must not restart automatically.

Host tests covered the time limit, fades, gain, invalid input and
shutdown on sustained tones and high levels. ARM simulation matched
the independent reference at every TX block in the normal and silent
runs. The simulated gate closed on DMA failure, input saturation and
both sustained signal cases. The tone and high-level injections
triggered after 24 and 50 blocks respectively.

T1 completed the bounded live run without a reported fault. The
12-second window contained 165,911 nonzero frames out of 576,000,
with peak 1,128 and estimated RMS 29 in PCM16 units. The gate closed
and stock audio returned. The listener spoke but could not hear the
monitored voice. The microphone hung in its usual cable position,
whereas earlier speech trials were close to the microphone. The
measurements cannot isolate the effect of gain from that change.
No separate acoustic coupling measurement was made.

### Microphone at normal cable distance

With the analog output closed and TX carrying zeros, T1 compared two
digital gains on the same DC-filtered samples. Both branches used the
same block gain rules and output scale as the live trial. Over the
12-second speech window including pauses, filtered input RMS was about
8.53 PCM16 units. Results combine four equal three-second bins, each
truncated to one eighth of a PCM16 unit.

| Before level control | Original | Higher sensitivity |
|---|---:|---:|
| Mixer gain | 3/32 | 3/4 |
| Smallest input magnitude producing a nonzero sample | 11 | 2 |
| Blocks reaching the RMS 8 threshold out of 12,000 | 0 | 1,771 |
| Estimated output RMS | 9.81 | 406.48 |

The original gain rounded 73.9% of nonzero filtered input samples to
zero. This fraction includes pauses. The higher gain acted before
rounding and let more blocks trigger automatic gain. Its output RMS
estimate rose by about 41× on this input. This ratio does not measure
perceived loudness. No candidate input clipping was reported during
the 24-second measurement. Stock audio returned.

The higher-sensitivity live image passed 12 ARM simulation scenarios.
On T1 the listener reported an improvement, noticeable delay and too
little level at normal distance. They moved the microphone closer.
The 12 s live window contained 349,610 nonzero frames out of 576,000,
peak 6,156 and estimated RMS 838. The first 4.5 s averaged RMS 405 and
the remaining 7.5 s averaged 1,013. The timing of the move is unknown.
The gate closed, the device shut down the monitor and stock audio
returned. These counters cannot measure microphone-to-ear latency.

### Faster response to quiet speech

Two opt-in builds use the same 3/4 mixer gain for the isolated
microphone at 48 kHz. The default mixer and delayed echo are unchanged.

| Setting | `KOZA_MONITOR_CABLE` | `KOZA_MONITOR_FAST` |
|---|---:|---:|
| RX to TX scheduling offset | 144 frames (3 ms) | 96 frames (2 ms) |
| Minimum block RMS for boost after mixing | 8 | 3 |
| Maximum automatic gain | 6× | 9× |
| Rise from unity to maximum with a sustained request | 80 ms | 4 ms |

The scheduling offset controls when a sample reaches TX. The gain ramp
controls how quickly a quiet onset becomes audible after a pause.
Neither value includes the delay through the analog and digital filters
in the codec. Both builds retain the 10 ms hold, immediate attenuation,
20 ms trial fades, DAC setting, peak and RMS ceilings and latched stops.
More low-level gain can amplify room noise and increase feedback risk.

**Host comparison.** `tests/monitor_cable_test.c` uses 100 ms of silence
followed by 200 ms of a 180 Hz sine with input peak 12. Values below
are digital RMS in PCM16 units, measured before scheduling.

| Part of the synthetic burst | Cable | Fast |
|---|---:|---:|
| First 20 ms | 93.62 | 794.52 |
| Remaining 180 ms | 95.89 | 880.62 |

A separate impulse test checks the first nonzero sample across counter
wrap. On the faster schedule only one TX block remains available for
processing. The monitor stops if TX has already reached the target.

**ARM simulation.** The fast image passed 14 scenarios. Each block
matched the reference for normal input and silence. During live output,
a delayed RX completion and a separate case with 47 TX words remaining
both closed the gate. The minimum before publishing is 48 words.

**Fast on T1.** One 28 s run completed all 28,000 blocks. At least 76
TX words remained at the publication check. No missed deadline was
reported. The 12 s window contained 287,712 nonzero frames, peak 6,888
and estimated RMS 1,029. The gate closed and stock USB audio returned.
The listener reported less delay but still noticed it, heard a rattle
and wanted more gain. The input differed between runs, so the RMS
difference cannot establish a gain ratio. The counters reveal neither
the source of the rattle nor the end-to-end acoustic delay.

### Preserving weak signals through the live monitor

The Fast path discards four low input bits before DC removal, truncates
again before the mixer and can readjust gain several times within one
low-frequency cycle. The opt-in `KOZA_MONITOR_SMOOTH` build takes signed
20-bit values in an int32_t. The board must sign-extend the samples.
The isolated stereo staging buffer uses four fractional bits until
`monitor_live_process` converts it to PCM16. Never send that intermediate
buffer to the output or mix it with music.

The 3/4 mixer rounds to nearest. The gain ceiling for a block is the
minimum allowed over the last 12 ms including the current block. For
48-frame blocks, it also checks the energy across the previous 24
frames and the first 24 frames of this block. This catches a crest
on a block boundary without waiting for future samples. Quiet speech
can receive up to 12× automatic gain. After a pause the gain rises
from unity to maximum in four milliseconds under a sustained request.
After speech ends, a brief hold and gradual decay avoid a sudden drop to
unity. The DAC setting, peak and RMS ceilings and latched stops are
unchanged. Extra gain on quiet sounds can also amplify noise and feedback.

**Host experiment.** Fit a 180 Hz sine with free phase and DC offset
over the last 400 ms of a 500 ms tone, 72 complete cycles. The residual
is the RMS of the unexplained signal divided by the fitted sine RMS.
The input peaks are signed 20-bit counts. Output RMS uses PCM16 units.

| Input peak | Fast RMS | Smooth RMS | Fast residual | Smooth residual |
|---:|---:|---:|---:|---:|
| 192 | 866.2 | 1,309.7 | 9.917% | 0.388% |
| 720 | 1,973.1 | 1,717.6 | 14.772% | 0.155% |

The quieter input gained level while the louder input lost some level.
These synthetic results show distortion in the digital path. They do
not isolate what the listener heard on T1. The Smooth ARM image passed
14 simulated scenarios, including comparison of every scheduled output
block against a separate reference. No Smooth hardware run yet.

### Half-millisecond monitor blocks

Build the isolated monitor with both `KOZA_MONITOR_SMOOTH` and
`KOZA_MONITOR_HALF` to use 24 frames per DMA completion at 48 kHz.
USB packet handling stays at 48 frames per millisecond. The monitor has
one block to publish the next result after RX completes. An active or
missed target stops the run.

| Host measurement | Smooth | Smooth with half blocks |
|---|---:|---:|
| First impulse on the TX timeline | 96 frames (2 ms) | 48 frames (1 ms) |
| 180 Hz input peak 192, output RMS | 1,309.7 | 1,309.7 |
| Same input, residual | 0.388% | 0.388% |
| 180 Hz input peak 720, output RMS | 1,717.6 | 1,652.4 |
| Same input, residual | 0.155% | 0.195% |

Each half independently meets the peak and RMS ceilings. Tone and
sustained-level detection still use a full millisecond. The first half
is scheduled immediately while a copy is retained to evaluate the pair.
Both builds stopped after 24 ms of the test tone and 50 ms of sustained
high level. The 12 s live window and 20 ms fades use the same frame
counts in both builds.

**ARM simulation.** Two half-block images each passed 16 scenarios.
Both completed 56,000 DMA blocks per nominal 28 s run. One kept the
analog gate closed and transmitted only zeros while computing the
monitor statistics. Its counters matched the simulated listening
profile on the same synthetic input. The listening profile matched
the reference output for every scheduled block. At 23 TX words left,
one below the half-block threshold, both stopped as expected. After
publishing the next descriptor, both images also stopped if the remaining
count had reached zero or unexpectedly increased.

The summary includes which low four-bit values occurred at the input,
how many blocks reached the gain threshold, how often maximum gain
would have exceeded a ceiling, and the minimum TX count after publication.
Variation in the low bits alone cannot separate signal from noise.

**Hardware work remaining.** Check the remaining TX words on T1 with
the gate closed before trying the shorter schedule with sound. A
simulated DMA clock cannot establish the real processing margin. The
impulse offset excludes codec filters, FIFO alignment and the acoustic
path. The 5 ms end-to-end target remains unverified.

### Frequency sweep and repeated monitor trials

`tests/monitor_quality_test.c` sweeps 41 pure tones from 85 through
285 Hz in steps of 5 Hz. Every point uses complete cycles over the
400 ms fit. The runs take the same source samples before format
conversion. Fast discards the low four bits as in the original trial.
The table shows the largest residual across the sweep for each input.

| Profile | Peak 192 | Peak 720 |
|---|---:|---:|
| Fast | 10.985% at 85 Hz | 17.076% at 105 Hz |
| Smooth | 0.428% at 85 Hz | 0.624% at 165 Hz |
| Smooth with half blocks | 0.428% at 85 Hz | 0.747% at 245 Hz |

With only non-overlapping 48-frame decisions the residual at peak
720 reached 4.725% at 245 Hz. The offset energy check brought every
point below 1% without changing the scheduled output time. This
regression criterion applies to these tones, levels and measurement
window. It does not bound distortion on actual speech.

The short stress tests run in the standard host suite. The optional
long form repeats 900 independent 12 s windows for each profile.
It varies the input frequency and level, adds DC and noise, injects
positive and negative impulses, wraps the block counter and verifies
that a stop stays latched. Use the following commands after
`./tools/check.sh` with the default build directory.

```sh
ctest --test-dir build/host -V -R '^(quality_|timing_|monitor_delay$)'
build/host/stress_smooth_test --three-hours
build/host/stress_half_test --three-hours
```

Both long host runs completed under address and undefined behavior
sanitizers. Each processed the same 518,400,000 synthetic frames.

| Profile | Blocks processed | Output RMS | Peak |
|---|---:|---:|---:|
| Smooth | 10,800,000 | 1,161.99 | 6,911 |
| Smooth with half blocks | 21,600,000 | 1,063.26 | 6,911 |

The durations describe the amount of input. Each window starts with
fresh monitor state. These tests provide no evidence about sustained
hardware timing, heat or continuous acoustic feedback.

### Dependence on the four lowest ADC bits

The host quality test also models a quiet onset after a 100 ms pause.
The 200 ms burst combines 200, 400 and 800 Hz at amplitudes 168, 84
and 42 in ADC counts. Its AC component is about 8.5 RMS in PCM16 units.
This is a synthetic signal near the level of the earlier cable trial.
The trial included pauses and no microphone samples were retained.

Only the low four bits change between cases. They either follow the
signal, stay at zero or contain pseudorandom values from 0 to 15.
Each pair below gives PCM16 output RMS in the first 20 ms and the
remaining 180 ms. Fast discards the four bits before filtering.

| Low bits | Fast | Smooth | Smooth with half blocks |
|---|---:|---:|---:|
| Signal | 802.9 / 882.4 | 1,245.7 / 1,336.3 | 1,247.8 / 1,336.3 |
| Zero | 802.9 / 882.4 | 1,245.1 / 1,333.8 | 1,247.3 / 1,333.8 |
| Random | 802.9 / 882.4 | 1,247.4 / 1,334.2 | 1,249.6 / 1,334.2 |

Both Smooth variants retained the level increase in all three cases.
With random low bits the last 20 ms of a 100 ms pause measured 3.5 RMS
for Smooth and zero for Fast. All three returned to unity gain.

The separate 180 Hz test at peak 192 shows how much the residual
depends on those bits. Fast measured 9.917% in all cases. Both Smooth
variants measured 0.388% with signal, 3.728% with zeros and 5.175%
with random values. The residual includes input noise. A changing
low-bit mask on T1 cannot identify which model is closest to the device.

### Estimating the codec and acoustic path

The impulse test starts at the input to the digital monitor. A separate
loopback experiment could estimate how much delay the rest of the path
adds. A driver emits a known short marker while the microphone return
to the driver stays disabled. Both DMA streams must use the same 48 kHz
timeline and a known frame origin. The microphone samples stay in RAM.

`core/monitor_delay.c` provides the template and offline estimator.
There is no device playback command in this helper. Its template uses
127 signed eight-frame pulses with zero mean. The output scale is a
bench decision. One measurement consumes and clears 2,024 signed
20-bit samples held in 8,096 bytes. The reference marker starts at
TX frame 48 relative to the first RX frame. Run the search after DMA
stops, outside the audio deadline.

The estimator searches for the strongest absolute correlation. It
rejects clipping, weak matches, peaks at or before the marker origin,
the far search boundary, and a competing peak at least two thirds
as strong outside one chip. Three successful observations must agree
in polarity and span no more than two frames. Their median is the
estimated lag. A zero return means no reliable measurement.

At 48 kHz, divide the lag in frames by 48 for milliseconds. The lag
includes the DAC and ADC paths, transducers, air travel, filter phase
and any TX/RX alignment error. Adding the digital scheduling offset
gives a bench estimate for the same geometry and clock settings. This
cannot separate air travel from filter delay, identify electrical
feedthrough or establish the delay perceived by a wearer.

**Synthetic results only.** Host tests recovered ten noisy lags from
1 to 959 frames and rejected ambiguous echoes. In a separate Cortex-M4
simulation a 141-frame delay followed by two low-pass sections gave
141, 142, 143 and 144 frames for poles at 12, 8, 4 and 2 kHz. A 1 kHz
pole pair yielded no estimate with the same injected noise. No marker
has been emitted on T1.

A separate ARM simulation checked the marker through the DMA ring.
Three markers used one TX channel. The other stayed silent and an
unrelated microphone impulse never appeared on either output.
Injected delays of 141, 142 and 140 frames yielded 141. An inverted
return at 95 frames yielded 95. Zero delay, silence, a strong echo,
clipping and inconsistent delays produced no estimate. Two DMA faults,
a damaged buffer guard and an out-of-range marker each aborted the
run. All 11 cases checked that the capture windows were cleared.

### Distinguishing a single tone from several harmonics

**First closed half-block run on T1.** The listener reported ordinary
speech. The analog gate stayed closed and TX carried zeros. After
27,445 published blocks, about 5.72 s into the green interval, the
24 ms tone detector latched a stop. RX and TX both reported block
27,446. At least 30 of 48 TX words remained at the pre-publication
check (minimum required 24). The predicted peak was 6,911. Shutdown
completed and stock audio returned. This partial run cannot establish
the full 28 s timing margin. The counters do not identify the sound.

**Reproduction on the host.** Several low harmonics can satisfy the
single-tone recurrence when adjacent samples differ very little.
The test combines 200, 600, 1,200, 1,800 and 2,400 Hz at equal input
amplitudes, sweeping the phase of the 1,800 Hz component. The original
detector classified at least 24 consecutive milliseconds as tonal
for all 20 phases.

The closed-output trial checks the same 48 frames again with neighbors
six samples away. Both fits must pass in the same millisecond. The
second fit allows a full period between neighbors. It needs no future
block. In the host test it rejected all 20 mixtures and stopped on
140 single tones (seven frequencies, 20 phases each) within 24–28 ms.
The simulated ARM run measured a 99 ms streak on the mixture with the
original fit and zero with both fits. A 4 kHz tone still stopped the run
at 24 ms. Noisy or changing feedback may evade the additional check.
The listening image keeps the original detector.

**Closed comparison on T1.** Both fits examined the same 12 s input
within a 28 s run. The longest streak was 37 ms for the original fit
and 0 ms for the combined test. The original 24 ms rule would have
stopped the session. All 56,000 DMA blocks completed, including 55,992
processed blocks. The minimum remaining count was 28 of 48 TX words
before publication and 26 afterwards. No missed deadline was reported.

All 16 low-bit values occurred. Predicted output RMS was about 937
with peak 6,910. The gate stayed closed, TX carried zeros and stock
audio returned. These results establish timing for this run only.
They cannot predict how the combined detector reacts to acoustic
feedback with the output open.

### Noisy and moving tones

A clean sine overstates the reliability of both earlier detectors.
Each missed millisecond resets the old 24 ms counter. The opt-in
`KOZA_MONITOR_TONE_NOISE` profile checks both spacings with a residual
energy limit of 25% at each spacing and stops on 24 hits in the last
28 ms. A 32-bit history keeps the expiring decision in bit 27. A gap
of four misses between 23 hits and one final hit still trips the stop.
Five misses let the first hit expire. The monitor keeps the original
peak, RMS, 50 ms high-level and 12 s duration limits. The history adds
no waiting to the TX schedule.

**Synthetic input.** Each of the three builds processes the same
2,688 cases independently. The input starts with 50 ms of silence
followed by up to 100 ms of tone at peak 220 in ADC counts. The noise
column gives the maximum absolute additive pseudorandom amplitude
relative to the tone peak. At each noise level there are eight phases
at each of 16 starting frequencies, with steady, rising and falling
frequency. Seven starting frequencies use a 300 Hz sweep over 100 ms,
the other nine use 500 Hz. Counts below are stops within the tone.

| Noise | Original | Strict dual fit | 24 of 28 | Latest stop, 24 of 28 |
|---|---:|---:|---:|---:|
| 0%, 3% or 5%, each | 384 | 384 | 384 | 25 ms |
| 8% | 160 | 54 | 384 | 25 ms |
| 10% | 66 | 11 | 384 | 25 ms |
| 15% | 0 | 0 | 384 | 25 ms |
| 20% | 0 | 0 | 384 | 28 ms |

The 20 five-harmonic examples still passed without a stop. These
cases helped select thresholds. They cannot establish the miss rate
on real feedback or the false alarm rate on speech. The detector
still skips near-DC fits and requires at least 500 RMS per window.

Run `ctest --test-dir build/host -V -R '^(sweep_|tone_fit|tone_noise)'`
after the standard check. In separate ARM simulation, both images
stopped a noisy rising tone after 25 ms. The closed build passed 18
scenarios including zero TX. The listening build passed 17 scenarios.

**T1 results.** Both 28 s trials completed 56,000 blocks with no
reported faults. Each included a 12 s monitor window, followed by
shutdown and a return to stock audio. The two inputs were different.

| Trial | Peak | Output RMS | Minimum TX words before / after publication |
|---|---:|---:|---:|
| Closed, predicted output | 4,721 | 960.15 | 26 / 24 |
| Live | 4,675 | 668.87 | 32 / 28 |

In the closed trial the original detector saw at most 14 consecutive
hits. The revised detector saw at most 17 hits within 28 ms. In the
live trial, 7,444 of 24,000 half blocks reached the gain threshold.
Full gain would have exceeded a ceiling on 1,114 half blocks. The
listener reported rustling distortion and audible delay. A clean DMA
report and a peak below the limit do not establish acoustic quality.
End-to-end latency has not been measured.

### Background after a quiet sound

The gain hold also amplifies background after a sound ends. The
optional `KOZA_MONITOR_SHORT_RELEASE` profile looks for 2 ms below
one PCM16 count RMS at the mixer. It then cancels the hold and returns
toward unity by two gain units per millisecond while the input stays
quiet. The usual rise, peak limits and TX schedule remain unchanged.

**Host measurement.** The pause test uses the same pseudorandom
background in both passes. The second pass adds a 100 ms burst at
200 Hz with a 5 ms taper. The table gives digital RMS after the burst.

| Time from end | Background only | Standard release | Short release |
|---|---:|---:|---:|
| 0–5 ms | 7.15 | 91.44 | 65.23 |
| 5–10 ms | 7.42 | 91.16 | 9.56 |
| 10–30 ms | 7.59 | 52.07 | 7.60 |
| 30–100 ms | 7.47 | 7.47 | 7.47 |

This isolates gain behavior on a quiet synthetic input. Noise above
the threshold can prevent the shorter release. It may also reduce
quiet syllable endings. The T1 listening trial above used standard
release. Whether this explains the reported rustling is unknown.

## Codec sidetone on T1 — 2026-12-18

The private bench SDK builds BES3005 as a subtype of BES3001. Its codec
map for 0x80 explains the stock value 0x187f: ADC and both channels on,
sidetone gain code 15, and the sidetone fed from the left loop ADC, which
bit 11 sets to ch1. Koza programs only the ch0 gain at 0x84, so ch1
carries nothing and the sidetone stays silent.

A first trial used the BES3003 map instead (gain at bits 7–12). The
register accepted every value and the run completed, but the listener
heard nothing. That map does not apply.

The second trial ran from the bench, outside this repository. It kept the
stock stream and replaced the CPU monitor with six 2 s steps in the green
window. Each step started with a 100 ms 1 kHz beep in TX. Step 1 kept
the sidetone muted and ch0 at −20 dB (409). From step 2 the ch0 gain was
4096 (0 dB), bit 11 was cleared so the sidetone reads ch0, and the gain
code went 15, 12, 9, 6, 3 (+6 to +30 dB on the SDK scale). The image
aborts if the microphone exceeds PCM16 16384 for 50 ms. It restores
0x187f and 409 at the end of the window and on any exit.

Closed output, no listener (T1, device 61): 56,000 blocks with no fault,
0x80 read back 0x101f after the last step, and 0x84 held 4096.
Microphone AC RMS per 500 ms:

| Step | ch0 gain | PCM16 RMS |
|---|---|---|
| 1 | −20 dB | 0.75–1.0 |
| 2–6 | 0 dB | 7.0–14 (25 with a sound in the room) |

The noise rises tenfold with the digital gain, so the floor comes from
the analog front end, not from rounding.

Audible, listener wearing both earbuds and speaking (T1, device 64):
56,000 blocks with no fault, the feedback guard never tripped, and the
headset returned to stock audio. Speech gave about 35 RMS in step 1 and
80–270 RMS in steps 2–6. The microphone level did not grow with the
sidetone gain, so no acoustic loop formed.

Listener report, subjective: own voice audible from step 2–3 (+6 to
+12 dB), some delay noticeable, step 6 (+30 dB) "loud, but far from very
loud". No rustle or rattle was mentioned. Asked afterwards, the listener
said the delay is smaller than with the CPU monitor. It has not been
measured.

## koza-headset M1 on T1 — 2026-12-18

Image `build/usb/headset.bin` (platform/bes3005/usb/headset.c): ISPI and
analog start, the continuous duplex engine, USB duplex at 48 kHz, output
gate closed. Bench client `t1_headset.py` (usbval); host check
`tools/headset_check.c` plays a 1 kHz digital sine at −12 dBFS and records
the microphone for 12 s. Counters come from the USB serial number at both
enumerations. All runs were silent; no listener.

| Device | Image | Result |
|---|---|---|
| 67 | 935da0e7 | Analog start and stop clean (status 0). Engine fault 62 (DMA TC) before the host enumerated: `dcd_init` keeps the bus detached for 250 ms while the 8 ms TX chain ran out. Reproduced in `sim/headset.py` once the stub waited too. Fixed by starting USB before the engine |
| 70, 74 | 6a37ad45 | Engine ran 20 s: RX 493 blocks, TX 19712. First run: the host opened the ALSA card too early (client fault). Second: host check passed, but 880 playback frames were dropped: the proportional-only TX control (about 20 ppm per frame, at most 0.45 %) let the 512-frame queue fill |
| 78 | 61ad98a4 | PI control on the mean queue depth, target 192 frames. No drops, no underruns. Final TX step 0x4189b694, +50 ppm from nominal. Microphone 36–69 RMS with a 26-frame run of exact zeros |
| 82 | 61ad98a4 | Same; raw capture saved. Zero runs of 8–17 frames recur every 1920 frames (198 runs, spacing 1920): one per RX block, when `capture_set_step` rewrites the RX step |
| 86 | ca580b43 | RX step update through 0xe4 bit 8 (ADC_PHASE_UPD) instead of bit 6 (ADC_EN). Periodic zero runs gone (35 short runs, no 1920 spacing). Microphone floor 5–12 RMS instead of 30–60. No faults, drops or underruns |

The bench's RX step change (0x8f, write 0xec, 0xcf) cleared ADC_EN, which
restarts the RX resampler: about 15 zero samples and a ramp at every
update, 25 times a second. Every earlier capture that tracked the RX rate
in hardware carried this artefact, including the CPU monitor runs where
listeners reported rustle. Whether it explains the rustle was not tested.

### Output dry run (M2) — device 90

`headset_out_dry.bin` (dead1727): the output build with the gate held
closed. The image read the calibration record at 0x3C07D000 itself and
matched this unit's CRC (otherwise status 36), wrote the calibration-derived
words and DRE_EN, ran 20 s (RX 493, TX 19751, no drops or underruns, step
+130 ppm) and restored the loader words (status 0 at both enumerations).
The sidetone field was set to +12 dB with the gate closed.

### First listening run with the output open (M2) — device 94

`headset_out.bin` (5586858d), with consent. The host played a 1 kHz sine at
−12 dBFS for 4 s, then silence; the listener spoke afterwards. Digital: no
faults, drops or underruns over 20 s; DRE words restored; T1 returned to
stock. The microphone barely picked up the tone (1 kHz amplitude 0.1–2.8
against a floor near 50), so the recording cannot show whether it played.

Listener: the tone was heard; no click was heard at gate open or close;
their own voice was heard through the +12 dB sidetone, but the delay was
unpleasant. Latency was not measured.

## Sidetone delay measurement on the table — 2026-12-18

Nine table runs (devices 107–30), nothing in the ears. The owner approved
table runs without a question each time. The `headset_latency` image steps
through codec configurations while the host plays a stimulus, and
`tools/echo_delay.py` looks for the sidetone echo behind the direct path.

- Clicks every 250 ms at 2-3 cm: 140 averaged clicks gave a response of
  about 10 PCM16 counts over a noise of 3. Not usable.
- White noise: the played signal hardly reached the microphone. The DAC
  digital gain 0xfffef is -17 / 4096 by the SDK scale, about -48 dB. With
  0xffe00 (-18 dB) and the earbud taped to the microphone, coherence reached
  0.9.
- After start the TX step strays by up to about 550 ppm and settles in
  about 9 s (direct-path lag 147.5 -> 142.8 ms). The latency image now
  waits 8 s with the sidetone muted.
- DAC half-band bypass shortens the playback path: 0x800 with the TX step
  halved by 0.42-0.44 ms, 0x1800 with it quartered by 0.61-0.71 ms, in three
  runs, with no drops. With 0x3800 the played noise reached the microphone
  with 25-40 dB more energy above 12 kHz; that setting is dropped.
- With the earbud at the microphone the sidetone howls at 5.6-5.75 kHz:
  from -12 dB taped, from -6 dB at 2-3 cm. The guard (fault 68) ended
  each howl.
- The sidetone echo itself was not found. At -18 and -24 dB its effect on
  the played-noise response stayed within the variation between reference
  segments, which comes from sub-sample drift of the TX path. Without a
  reference microphone this bench cannot give the absolute sidetone delay.

Next: a listening comparison of the sidetone with and without the DAC
half-band bypass (`headset_ab`). Its dry build ran on T1 (device 34) without
a fault.

### Listening comparison of the DAC half-band bypass — device 38

The owner's consent, earbuds in the ears, host silent, sidetone at +12 dB:
A default filters, B HBF3 bypassed, C HBF2-3 bypassed, A again, 5 s each with
a muted 0.7 s gap. Digital: no fault, drop or howl; the microphone carried
speech at 70-190 PCM16 RMS throughout.

Listener: the delay was there in every segment, and which was shorter was
hard to tell. B and C sounded no different from A, and the gaps were heard.

So the bypass leaves the sidetone intact, and up to 0.63 ms less in the DAC
path is not noticeable. The delay comes from a part of the path that Koza
cannot change, or is a comb effect against the bone-conducted voice at any
delay the codec allows. The ADC low-latency row saves less than the DAC rows
and is not worth a listening run. Koza keeps the default filters.

## USB volume on the DAC gain — 2026-12-18

koza-headset now has the UAC2 feature unit (mute, volume 0 to -60 dB in 1 dB
steps). The volume sets the DAC digital gain word through
`core/volume.c`: full volume is the ceiling 258/4096 (-24 dB), 24 dB above
the fixed -48 dB of the earlier builds, and playback stays muted until the
host sets the volume. `engine_dac_gain()` rewrites 0x90/0x94 with the 0x98
latch while running. The bit 20 zero-cross option is still unset, so a
volume step may click.

Device 46, gate closed: `headset_check` set -30 dB through alsa-lib
(element "PCM"); the serial number reported the word 0xffff8 (8/4096) and the
session ran 20 s without a fault. Not yet heard.

## Transparency levels on the key — 2026-12-18

koza-headset now takes the pads with `t1_begin` (GPIO4 pull-up, LED outputs)
and restores them at the end. A key tap steps the sidetone through off, +6,
+12 and +18 dB, starting at +12 dB; the RGB LED shows off, blue, green or red.
The serial number carries taps << 8 | level. Its 15-word form ran to 270
bytes, past the one-byte bLength, and the host could not read it; 14 words
make 252 bytes, with a static assert.

Device 60, gate closed, 20 s: pads taken and restored, no false tap with the
key untouched (taps 0, level 2), volume -30 dB as 0xffff8, no fault. Taps and
the levels have not been pressed or heard yet.

## koza-headset built by CMake — 2026-12-18

The headset images are CMake targets (`headset_images`) with the project's
strict warnings; `tools/tinyusb.sh` prepares the pinned TinyUSB 0.21.0 copy
once, with the same edits the script build made. The warnings found one sign
conversion in the TX trim. `tools/check-usb.sh` builds the target and copies
the images to build/usb for the bench. Device 64, the CMake dry image, 20 s:
no fault, volume -30 dB as 0xffff8, no false tap.

## Listening to volume and transparency levels — device 68, 2026-12-18

In ears, `headset_out` built by CMake, host volume -24 dB (DAC word 0xffff0,
about the level of the earlier tone runs), 4 s of 1 kHz, then speech and four
key taps: +12 -> +18 -> off -> +6 -> +12 dB.

Digital: all four taps counted, level back at +12 dB, no howl, no engine
fault, one TX underrun in the session (earlier runs had none).

Subjective (the owner): the tone was "quiet to normal"; each tap changed what
was heard; +6 and +12 dB were preferred; the delay at +6 dB is "tolerable, but
I'd like it shorter"; no click or gap noticed.

Decision: +18 dB is dropped; the key steps off, +6, +12 dB, starting at +12.
The single underrun is open.

## The single TX underrun — 2026-12-18

The engine now records the TX block of the last underrun, and the serial
number carries it in the underrun word (count, capped at 255, | block << 8).
Eight silent runs of `headset_out_dry` (devices 70-105, host volume -24 dB,
4 s tone, 12 s client, 20 s session) gave no underrun at all.

Likely cause, not confirmed: the client ends with `snd_pcm_drop` and the
host stops the OUT packets before SET_INTERFACE 0 reaches the device, so the
queue can run dry in between and the engine counts it. The listening run had
the gate open and key taps, which the dry runs lack. The next audible run
will show the block of any underrun; one near the end of the client's 12 s
would confirm the stream-end race.

## Media keys on the headset button — 2026-12-18

koza-headset adds a HID consumer-control interface (interface 3, EP 0x82
IN, 10 ms) on the fixed TX2 FIFO. A double press sends Play/Pause (0xcd),
a hold Next Track (0xb5), each followed by a release report. TinyUSB's
dcd_edpt_open is renamed in the prepared copy; Koza's own opens only 0x82
and only with the expected FIFO layout.

Device 105, `headset_out_dry`, 20 s: four interfaces, HID class on
interface 3, EP 0x82 IN; Linux created an input device and a hidraw node;
no fault, no underrun. No key was pressed, so no report was sent on T1.

## Equalizer presets from the host — 2026-12-18

koza-headset runs `eq_render` (core/equalizer.c: flat, warm, clear) on each
48-frame USB packet before the playback queue. The host selects the preset
through HID feature report 2 (one byte); media keys moved to report 1. The
preset is in serial word 11 << 16. `tools/koza_eq.py` reads and writes it
through hidraw.

The image RAM is nearly full: the HID class and the equalizer overflowed it
by 72 bytes. HID buffers went to 8 bytes and the pad and USB start code to
the start region; about 150 bytes remain.

Device 109, `headset_out_dry`, 20 s: no fault, no underrun. hidraw for
cafe:4b5c is root-only on the bench host (no udev rule), so no preset was
set on T1 yet.

## Listening to the equalizer and the media keys — 2026-12-18

In ears, `headset_out`, host volume -24 dB, 12 s of white noise; the host
set flat -> warm -> clear -> flat at 3 s intervals through
`tools/koza_eq.py`, and each read back (devices 113 and 117). No fault, no
underrun.

Subjective (the owner): the presets differ audibly; no preference yet. The
double press of the first run paused or resumed the desktop player
(Play/Pause reached the host).

Button-only run, `headset_out_dry`, the owner holding the earbud and
starting on the green LED (device 125): 2 holds and 1 double press
counted, no fault. No player was running, so Next Track was not observed
on the host; it is sent on the same path as Play/Pause. After the return
the stock firmware enumerated twice (device numbers 5, 7, after the bus
numbering wrapped from 127) and the bench client flagged it; the Koza
report was clean.

## Five-minute session and the stream-end underrun — 2026-12-18

The bench guard is a 100 ms SysTick counter (550 ticks in
`extended_guard.bin`); for long modes the bench writes the session plus one
minute into it. `headset_long_dry` runs 300 s; the host client plays and
records for 290 s.

Device 8: 300 s, no fault, 299,887 TX and 7,489 RX blocks, nothing dropped,
no capture gap over 290 s, the TX step steady after the first seconds (336
rate updates, most during settling). One underrun, at TX block 291,354: the
moment the client stopped sending after its 290 s, before it closed the
stream. That confirms the stream-end race behind the single underrun of
device 68.

The engine now counts an empty queue as an underrun only when playback data
arrives again; `engine_flush` (the host closing the stream) drops it. The
simulation checks both: no underrun when the host stops 400 ms early, one
for a 30 ms pause mid-stream.

## Thirty-minute session — 2026-12-18

`headset_soak_dry` (gate closed), bench guard 31 min, host client 1,790 s of
playback and capture at host volume -24 dB. Device 12: 1,800 s, no engine or
analog fault, 1,800,721 TX and 45,012 RX blocks, no underrun, nothing
dropped, no capture gap (longest zero run 19 frames), 360 rate updates. The
image returned and the stock firmware came back. After the client closed,
the final serial showed the DAC word 0xffffa and the nominal TX step, which
suggests the desktop sound server reopened the card with its own volume in
the last seconds; not investigated.

## Ten minutes of music from the desktop player — 2026-12-18

`headset_music` (gate open, 600 s). The bench client only set the host volume
to -24 dB and left the card to PipeWire, which listed "Koza Duplex" as a
48 kHz stereo sink; the listener played music from their own player.
Device 19: 600 s, no engine or analog fault, 600,013 TX and 15,000 RX blocks,
no underrun, nothing dropped, 350 rate updates, no key presses. The howl
statistic reached 1 loud capture block (the guard trips at 2), most likely
the music leaking from the earbud into the microphone. The image returned and
the stock firmware came back. Listener report: see below.

## SRAM outside the image — 2026-12-18

`headset_memtest_dry` writes each word's address, then its inverse, over
0x20000400-0x20005eff and 0x20018000-0x20027fff, and reads both passes back,
before a silent 20 s session. Device 21: no failing word, and the session,
the return and the stock firmware's return all worked afterwards. So the SDK's
160 KB holds on T1: banks 3 and 4 above the RX slots are real, separate RAM,
and the session relies on nothing below 0x20005f00 except possibly the first
KB, which was not touched.

Listener report on the music session: at full desktop volume the music was
too quiet ("not loud enough"); no clicks, gaps, hiss or distortion; transparency
at +12 dB did not get in the way of the music.

## Volume ceiling at the stock cap — 2026-12-18

The ceiling moves from 258 (-24 dB) to 852, the magnitude of the -25.5 dB cap
already written into this T1's stock firmware, translated from the stock
table's scale (see hardware.md). Device 25, `headset_out_dry` at host volume
0 dB with the gate closed: the DAC word read 0xffcac (1,047,724) as
intended, no fault. Not yet heard.

## Music at the stock cap, then 6 dB more — 2026-12-18/19

Second ten-minute music session, ceiling 852 (device 31): 600 s, no fault, no
underrun, nothing dropped; the DAC word sat at 0xffcac, so the listener ran
the desktop volume at full. Howl statistic 1 again. Listener: louder, still
not enough at full volume, "maybe +6 dB"; at full volume +12 dB transparency
is too weak under the music.

Changes, at the listener's request:

- Ceiling 1704 (-7.6 dB SDK scale), 6 dB above the stock cap.
- Transparency levels off, +6, +12 and +18 dB again (LED red for +18).
- The howl guard no longer ends the session while the sidetone is on: two
  loud 40 ms capture blocks mute the sidetone and playback goes on (count in
  the howl word's high 16 bits); with the sidetone off, only a second of
  full-scale capture ends the session (68). Louder music leaking into the
  microphone must not stop playback.
- The image outgrew 0x20010000 by 16 bytes. The RX slots move to
  0x20018000 (SRAM proven by the memory test) and the RAM region grows to
  0x20018000.

Device 33, `headset_out_dry` at host 0 dB with the gate closed: DAC word
0xff958 as intended, capture without gaps from the moved slots (longest zero
run 3 frames), no fault. Not yet heard.

## Third music session: host resets drop the card — 2026-12-19

Ceiling 1704, levels up to +18 dB. Listener: volume now normal. Device 39.
At 77 s the host reset the device ("reset full-speed USB device", kernel
log); it re-read the serial number, found the live counters changed and
reported "device firmware changed", so it dropped and re-enumerated Koza
Duplex (device 40) and the sound card went away. Playback came back. From
77 s to 308 s: 23 key taps, the howl guard muted the sidetone 7 times (most
consecutive loud blocks 13), 30 underruns, the last at TX block 307,687, and
the TX step drifted to 0x40b163bc. At 308 s another reset, then the same
change of serial, then descriptor reads stalled (-32) on devices 42 and 43,
the hub power-cycled the port, device 44 stalled GET_CUR sampling frequency
and SET_INTERFACE on interface 2 (-32), and Koza Duplex left the bus at 319 s.
No engine or analog fault was reported up to 314 s. The stock firmware came
back at 339 s; the final report was not read. The listener reports a bad USB
connection.

Change: the serial number (string 4) is now built at the host's first read
after each connect and held, so a bus reset finds it unchanged; string 5
serves the live counters on request. Not yet tried on T1.

### Host bus reset on T1 with the held serial

The bench gained a `reset_dry` mode: `headset_out_dry`, and about 5 s into
the host client's stream it issues USBDEVFS_RESET to Koza Duplex, reading
string 5 before and after. The fixture needs a uaccess udev rule for the
cafe:4b5c USB device node.

- Device 57: the kernel logged "reset full-speed USB device number 57" and
  nothing else; no "device firmware changed", no re-enumeration, the device
  number stayed 57 and string 5 read live counters before and after. The
  host client's open PCM failed with EBADFD at the reset, as snd-usb-audio
  stops open streams on a reset; a sound server reopens them.
- Device 61: the same, and a new host stream opened 2 s after the reset ran
  until the session ended at 20 s (Input/output error at the end of the
  session, as the image left the bus). SET_INTERFACE, the sampling-frequency
  request and the rate tracking worked after the reset: rate updates went
  from 91 to 289, mean queue 192, no underrun, no fault.

The stalls seen in the third music session came after the serial changes
forced re-enumerations on a link that kept failing; they did not appear with
a clean reset. Whether a host reset during a PipeWire stream now goes
unnoticed is not yet heard.

## Fourth music session, held serial — 2026-12-19

Same hub port. Device 64: 600 s, no fault, no underrun, nothing dropped, 323
rate updates, no host reset in the kernel log. Six key taps, ending at +18 dB;
the howl guard muted the sidetone once (most consecutive loud blocks 7) and
playback went on. Listener: fine; asked for a mains hum filter on the
microphone and a host control for the transparency level.

## Transparency level from the host — 2026-12-19

HID feature report 3 carries the transparency level (0 off, 1 +6, 2 +12,
3 +18 dB); the device applies a request on its next poll, as a key tap, and
the key steps on from there. `tools/koza_ctl.py` replaces `koza_eq.py` and
sets both settings. Device on T1, `headset_out_dry`, gate closed: the tool
read level 12 at start, then set 18, off and 6, each read back, and set the
clear preset. The final report showed level 1 (+6 dB) and preset 2, no fault.
Not heard.

## Mains hum in the microphone

The listener hears hum in transparency. Every T1 capture on the bench shows a
50 Hz line about 30 dB above the 20–400 Hz floor (PCM16, microphone gain
-20 dB), some also 150 Hz; nothing at 60 Hz. The transparency path runs
inside the codec, so a CPU filter cannot reach it. The codec's IIR (0xe0,
ADC IIR routed by 0x84 bit 30, sidetone through it by 0x80 bit 9) could, but
the SDK gives no coefficient address for this chip; its only coefficient
loader is in prebuilt BES2300 libraries with a different codec.

## Finding the IIR coefficient memory — 2026-12-19

Eight silent `headset_peek_dry` sessions (devices 73–98), facts in
codec-interface.md section 8. Order of events: a dump of +0x2000 showed the
stock DAC equalizer; writes to +0x2140 did not hold, and routing the
microphone through IIR_A sent the capture to full scale (fault 68, twice);
a write test mapped the 80-word banks at +0x2000/+0x2200; gains in those
banks changed nothing; switching the IIR clock source hung T1 until the
guard reset it; a coarse write scan of the codec window found the banks at
+0x3000/+0x3200; zeroing b0 there silenced the capture for exactly 4.0 s,
and a 50 Hz notch stage lowered the 50 Hz line by about 14 dB (from +8.4
and +9.9 dB in the pass phases to -4.9 dB, other lines unchanged). The stock
coefficients read at +0x2000 stay on the bench only.

### Hum notches and the sidetone — 2026-12-19

In the ear (+12 dB transparency, silence playing, about a minute): IIR_A with
50 and 150 Hz notch stages on ADC channel 0, then the same with 0x80 bit 9.
The listener heard the hum in every phase and no clicks or other changes.
The capture from those phases lost the 50 Hz line (+11.8 to +0.9 and -0.6
dB) and 150 Hz in the first of them, so the filter ran but the sidetone does
not go through it.

Table test of IIR_D (earbud fixed at the microphone, sidetone off, 1 kHz
tone at -6 dB): the stage memory is +0x2000; gain 0.5 lowered the tone by
5.6 dB, b0 = 0 removed it, the +0x2200 bank had no effect. Next: in the ear,
notches on IIR_D, to learn whether the sidetone is mixed in before it.

In the ear, notches on IIR_D (+0x2000, both channels, 0x8c bits 28–29) left
the hum unchanged. At +6 dB (blue) the listener hears no hum. Then bit 9
with both IIR_A channels at zero gain, and with notches, the phases marked by
the LED (the peek image may now write the GPIO output word 0x40001000): no
audible difference in any phase, so the transparency did not pass through
the filter. Right after, on +12 dB, the listener heard a clear, wandering
50/60 Hz hum, like electrical pickup. T1 had been re-plugged just before
(new device number on the hub).

### Hum recordings and the microphone gain search — 2026-12-19

Two recordings: 83 s with the output closed (stopped by unplugging), 290 s
with +12 dB transparency. In both the 50 Hz line moves between about +12 and
+21 dB (re 1 LSB) with the listener's hand; the rest of the capture is about
10 LSB rms in a quiet room. Then three silent sessions with analog access
(codec-interface.md section 9): the SDK's PGA gain fields do nothing on T1,
and no single bit of p1 0x73/0x79 changes the level repeatably. The hum
search ends here: no codec filter reaches the sidetone, and no microphone
gain control is known.

## Microphone volume control — 2026-12-19

A UAC2 feature unit (id 8) now sits between the microphone terminal and the
IN stream: volume 0 to −60 dB in 1 dB steps and mute, like the stock
firmware's capture control. The gain is applied in software when the 20-bit
RX sample becomes PCM16, so the sidetone cannot change with it; 0 dB is +20
dB over the previous top-16-bit conversion. Silent `long_dry` session on T1
(device 36), steps set through ALSA with `tools/koza_ctl.py mic`: 0 dB gave
59 rms in the quiet room; −20, −40 and −6 dB measured −19.6, −38.7 and −5.7
dB from it; mute gave exact zeros for 6.1 s (the bench client then reports
a capture gap, as expected).

Correction the same night: the headset image writes 4096 (0 dB) to 0x84,
not the stock table's 409; only the engine simulator starts with 409. The
old capture was already at the ADC's 0 dB, so +20 dB over it is not the
stock level. The range is now −60 to +20 dB with 0 dB at the old level.
Second silent session (device 40): +20 to 0 dB −22.8 dB, 0 to −20 dB −18.9
dB, +10 dB +9 to +12 dB (the room varied), mute exact. PipeWire restored its
saved 100 % at enumeration, which is now +20 dB.

## Hum filter on the recording — 2026-12-19

The headset now loads four IIR_A stages at engine start (80 Hz high-pass,
notches at 50, 100 and 150 Hz, `core/mic_filter.c`) and routes the
microphone through them from the first poll; HID report 5 switches the route.
Silent `long_dry` session (device 43), three off/on pairs of 10 s set with
`tools/koza_ctl.py hum`: 50 Hz +6 → −15 dB, 100 Hz −3 → −18 dB, 150 Hz −4
→ −17 dB (re 1 LSB, mic at 0 dB), 300 Hz–3 kHz unchanged within the room's
variation. No fault, no howl count. The sidetone is not filtered (section 8).

## 30 minutes of duplex through PipeWire — 2026-12-19

`headset_soak_dry` (output gate closed), started by the bench in the new
`pw_soak_dry` mode, which only sets the volume and leaves the card to the
sound server. `pw-cat` played a 200–1150 Hz tone ladder at −24 dBFS to the
Koza sink and `pw-record` recorded its source for the whole session (device
46). Final counters: no engine or analog fault, 45,016 RX blocks (1,800.6 s),
1,800,668 TX blocks, 0 underruns, 0 dropped frames, 233 TX step updates,
queue at its 192-frame target, no howl count. The 1,800.7 s capture has no
zero run of 1 ms or more after the first 88 ms of the stream. The analog
output stayed closed; the 1,024-frame jumps seen with the old bridge
firmware were a host-side question and are not checked by this run.

## Round trip with 5 ms capture blocks — 2026-12-21

The same table measurement as on 2026-12-18 (`headset_latency`, white noise
at -18 dB, earbud taped to the microphone), with `KOZA_CAPTURE_MS` 5. Device 12.

- Direct-path lag from host playback to host capture: 81.5 ms. On
  2026-12-18, with 40 ms blocks, it was 141.4-142.8 ms. The 60 ms gain is
  what the change predicts: a backlog of 20 ms plus half a block, instead of
  80 ms plus half a block.
- What is left is mostly host buffering, not firmware. The bench client opens
  both PCMs with 80 ms ALSA latency, and the playback queue target is
  192 frames (4 ms).
- After 8.3 s the session stopped on the feedback guard (fault 68,
  `howl` 200): 1 s of consecutive blocks with a sample above half range. With
  the earbud taped on, the played noise alone is that loud. The guard window
  is the same 1 s as with 40 ms blocks. Seven 1 s windows were measured
  before the stop.

## Volume clicks and the zero-cross gain update — 2026-12-21

The listener heard clicks while changing the volume in the player. Koza
wrote the DAC gain words 0x90/0x94 without bit 20. The SDK sets that bit at
codec open as "DAC zero-crossing gain adjustment", so a new gain takes
effect only where the signal crosses zero. The engine now ORs bit 20 into
every gain it writes.

On T1 (device 21, silent `dry` session with the volume set to -24 dB) the
bit read back with the gain (engine fault 0, DAC word 0xfff94), and there
were no underruns or drops.

The same build (dcd99124693f) was written to flash with consent. The owner
listened to music through it while changing the volume in the player: no
clicks any more.

## 30 minutes of duplex through PipeWire from flash — 2026-12-21

Koza from flash (dcd99124693f, output open, 5 ms capture blocks, started at
power-up). `pw-play` sent a 440 Hz tone at -60 dBFS to the Koza sink and
`pw-record` recorded its source. The live counters were read every 10 s
(183 reads). Results:

- Every read: engine and analog fault 0, 0 underruns, 0 dropped frames,
  queue at 192 frames.
- RX blocks 360,036 (1,800 s at 5 ms).
- The 1,809.9 s recording has no zero run after the first 23 ms of the
  stream.

## Why the hum filter saturated after power-up — 2026-12-21

Reproduced first:

- On Koza from flash (cold start), `koza_ctl.py hum on` gave fault 68 in
  about 1 s (howl 0x100c8: the sidetone was muted, then 200 loud blocks).
- The same in a RAM `peek_dry` session after the stock firmware had played
  nothing.

Tried, with no change:

- The IIR clock from the crystal (CMU 0xa4 = 0x232, the IIR module held in
  reset while switching; no hang).
- The same stages copied into the +0x3200 bank. That bank does not change
  by itself, so it is not state memory.

The cause: stages 4–7 of +0x3000 held random words. With pass-through
(b0 = 1.0) in stages 4–7 the filter ran clean. An unstable stage written at
position 7 alone, with the count still 4, brought the saturation back at
once. So IIR_A runs all eight stages, and the count in IIR_CFG does not limit
them.

The engine now writes all eight stages, pass-through after the configured
ones, and the hum filter is on by default again (`KOZA_HUM_FILTER` 1). In
`peek_dry` (device 50) the engine had written b0 = 0x08000000 into stages
4–7, the route was on from the start, and there was no fault and no howl
count for the first minute.

### Hum filter from flash after a power cycle — 2026-12-21

The fixed build (707c37fca723) was written to flash with consent. T1 was
unplugged and plugged back in, so the codec memory was random again.

- Koza started with the hum filter on. For the first minute: no fault, no
  howl, no underruns or drops.
- Captures through PipeWire, 4 s each, filter on / off / on (dB re 1 LSB):
  - 50 Hz: -10.7 / +12.4 / -8.4
  - 100 Hz: -9.7 / +2.7 / -14.6
  - 150 Hz: -12.1 / -0.7 / -10.7

  1 kHz varied with the room (-19 to -11 dB).

