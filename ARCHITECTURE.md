# Koza architecture

- `core/` holds deterministic C17 state machines. The caller owns storage and supplies time. No hardware includes.
- `app/` connects events to core logic. The bring-up application publishes diagnostics in a fixed mailbox.
- `platform/cortex-m4/` owns exception entry and startup. `platform/bes3005/` owns memory layout and future SoC drivers. `boards/kz-t1/` owns board-specific wiring and policy. Keep assumed wiring out of SoC code.
- `sim/` describes the virtual machine. `tests/` exercises host code. `tools/` runs both targets. Build products are disposable.
- The simulator loads ELF segments in place, including initialized data. Startup clears BSS. A standalone reset and a call made by a resident loader have different entry, stack, vector and return contracts.

## Decisions

Record one decision per numbered file in docs/adr. Include context, decision, consequences and status. Preserve old decisions by linking their replacement. [Initial decision](docs/adr/0001-foundation.md).
