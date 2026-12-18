# 0003 — Features follow the single cable microphone

Accepted 2026-12-18. The codec sidetone was confirmed on T1 the same day
([journal](../journal/codec.md#codec-sidetone-on-t1--2026-12-18)).

## Context

T1 has one mono microphone on the cable and none at the ears
([hardware.md](../hardware.md#microphone)). A CPU monitor (`core/monitor*.h`) mixed the
microphone into the DAC stream in 0.5–1 ms blocks. On T1 it completed
its runs but the listener reported latency, rattle and a rustle. The
codec of the related BES3001 has a hardware sidetone: an ADC to DAC
path inside the codec with −24…+36 dB gain in 2 dB steps
(see [0002](0002-sdk-on-the-bench.md)).

## Decision

- Transparency means hearing one's own voice. Its implementation is the
  codec sidetone if T1 confirms the path, with gain under user control.
- Freeze the CPU monitor. Delete it once sidetone is confirmed. Revive it
  only if the hardware path is absent or unusable. Done: deleted after the
  T1 confirmation; tag `lab-2026-12-18` keeps the code.
- Remove listener ANC from the plan. It needs a microphone at each ear.
- Noise suppression targets the uplink: microphone to USB, for the
  remote listener.

## Consequences

- No feedback detectors or gain ramps in the playback path.
- Latency is set by the codec. It is measured once, not tuned.
- Cable handling noise remains audible in any transparency mode.
