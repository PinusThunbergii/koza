# Stage 1 · Cortex-M4 bring-up

Interface baseline: bes3005-spec v0.1.0, commit `f2dd3e011ad963de0ad4c90bb4992d9e90fc1979`. The build has no dependency on the specification checkout. The model implements SIM-01 and SIM-02. CPU-01 is a family reference only.

## Reproduction

Run `./tools/check.sh` and inspect `build/arm/Testing/Temporary/LastTest.log`. The ELF contains the initial stack pointer, reset entry, 14 further core exception slots, BSS initialization and a SysTick handler. Other core faults stop with 0xBAD00001. External device IRQs are not modeled. The simulator sets the vector base. Its ELF loader initializes data in place.

| Virtual resource | Contract |
|---|---|
| Code | 16 KiB at 0x20004000. The callable probe occupies a fixed section at 0x20006000. The linker checks overlaps and a 256-byte probe budget |
| Data | 14 KiB at 0x20008000. The mailbox comes first, followed by static data |
| Stack | 2 KiB ending at 0x2000C000. The link check reserves space but cannot measure runtime high-water marks |
| Timer | SysTick reload 23999 at an assumed 24 MHz, one interrupt per millisecond |
| GPIO | Renode DesignWare fixture at 0x40001000. Active-high input on 4 and RGB outputs on 3/2/1. This is a virtual contract only |

The first four mailbox words hold the KOZA marker, elapsed milliseconds, accepted presses and missed sample periods. The next eight pairs hold timestamp and RGB code. Read only the last eight valid pairs by press index modulo eight while paused. The foreground owns the trace. This is a minimal event history, not a crash recorder.

The test injects a 10 ms pulse followed by three 40 ms presses with 30 ms releases. Expected observations are zero events after the pulse, blue/green/red in order, three total presses and no missed samples. The input bit remains high during color reads. On 2026-12-16 Renode 1.17.1 produced 230 ticks over 230 ms and the first accepted event at 71 ms. These numbers describe simulated time only.

## Returning probe and hardware boundary

The separate `probe.bin` contains a single Thumb C function, embedded byte-for-byte into the simulator image. It checks eight local words and returns the seed XOR 0x4B4F5A41. A seed of 0x12345678 must return 0x597B0C39 before the application can proceed. The local GCC 16.2 build produced 80 bytes with 40 bytes of static stack use. Recheck size, disassembly and stack usage for each compiler. The probe exercises only its own stack, never the full SRAM.

**No KZ T1 hardware run yet.** The complete koza.elf assumes a virtual reset, simulated clock and virtual pads. Do not send it to the device. Before a separate returning probe test, establish the caller's reserved RAM, stack alignment and available space. Record the hash of the tested probe, return value and post-return USB state. Confirm actual timebase, interrupt ownership, RAM limits, pin polarity and electrical configuration separately. Keep physical pad writes disabled until verified. A passing probe alone does not close stage 1.
