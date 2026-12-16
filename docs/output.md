# T1 analog output preparation

**Status on 2026-12-16** — the connected load is unknown. The Koza
experiments have not enabled the analog output channels. There is no
verified PMU sequence, physical mute test or measured output voltage.
This procedure starts with the stock device on a bench. It does not
authorize an analog start from the digital bridge.

## Calibration integrity

Evidence comes from bes3005-spec v0.20.0 AUDIO-09. Two reads from one
T1 matched its earlier archive. The observed record is 40 bytes at
offset 0x7d000 in a 512 KiB archive. Its version is 3. The CRC covers
bytes 8 through 39. The remaining calibration fields are opaque.

Build with `./tools/check.sh`. Run the offline checker on an existing
local copy belonging to the same unit. It accepts either a record or a
complete 512 KiB archive. Do not commit either file.

```sh
build/host/calibration_check /path/to/local-copy.bin
```

Exit code 0 means the envelope and CRC match. Code 1 rejects the
header, version or CRC. Code 2 indicates a usage, size or read error.
The [board validator](../boards/kz-t1/calibration.c) has no hardware
access. It is compiled for Cortex-M4 separately from the USB images.
The check cannot identify an individual T1 or judge the coefficients.
Preserve the original sector. Stop on mismatch. Never auto-repair,
substitute another unit's data or run calibration as a fallback.

## Evidence needed before an analog test

| Item | Evidence so far | Next observation |
|---|---|---|
| Digital gain | Offsets 0x90, 0x94 and 0x98 read zero twice in the loader | Confirm the active gain and latch separately |
| Physical mute | No electrical evidence | Compare a known reference signal with mute asserted and released on the same dummy load |
| Power and bias | Digital TX drains with both output channels disabled | Identify output topology and rails, measure supply current, bias and settling at each transition |
| Calibration | Record integrity only | Verify field meanings, units, bounds and how each channel uses them |
| Failure handling | Digital RAM runs returned to stock audio | Measure mute, stream stop, loss of USB and reset on the bench before connecting transducers |

## Bench sequence

1. Disconnect transducers. Identify the return conductor for each channel
   and whether either terminal is actively driven. Select a resistive
   load and power rating from verified output specifications. Record
   resistance, rating, wiring, device revision and supply conditions.
   Unknown wiring or load is a stop condition.
2. Use appropriately rated differential or isolated measurements across
   each load. Do not connect an earth-referenced ground clip to an unknown
   output leg or remove protective earth. See the
   [Tektronix floating measurement guide](https://www.tek.com/en/documents/technical-brief/floating-oscilloscope-measurements-and-operator-protection).
3. Record the scope model, differential probe ratio, DC coupling, range,
   sample interval, bandwidth and zero-input noise. Set voltage, current
   and thermal stop limits from the verified bench and device ratings
   before power-up. Reject clipped or incomplete traces.
4. Capture stock idle, start with silence, steady state, stop and return
   to idle. Repeat for both channels. Save raw traces and timing markers.
   Check differential DC, excursions and supply current. A silent source
   alone cannot distinguish a working mute from an inactive source.
5. Keep Koza analog enable pending until the reference, calibration
   semantics, power sequencing and independent mute are reviewed.
   The first powered Koza experiment should retain the dummy load
   through shutdown and reset. Verify the shutdown path before any
   listening test.

## Analyze a capture offline

Export simultaneous differential voltages in volts and time in seconds
with the exact CSV header `time_s,left_v,right_v`. Supply four increasing
times from the trace markers. The example uses illustrative times only.

```sh
python3 tools/output_trace.py trace.csv --cuts 0.1 0.3 1.0 1.2 > summary.json
```

Each boundary belongs to the new window. The five windows are before,
startup, steady, shutdown and after. Each must have at least two samples.
The tool reports sample means, extrema, peak-to-peak voltage and the
signed largest absolute sample with its time. It reports the smallest
and largest sample interval. Inspect gaps and verify uniform sampling
before interpreting the steady mean as DC. Peaks between samples can
be missed. There are no built-in voltage acceptance limits. Only
synthetic traces have been tested so far.
