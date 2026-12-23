# Koza architecture

- `core/` holds deterministic C17 logic: filters, gestures, settings records, the FFT and the noise suppression. The caller owns storage and supplies time. No hardware includes, no register addresses; every module has a host test in `tests/`.
- `app/` is the firmware's entry and session: `app/main.c` (`koza_usb_main`, who calls it, the polling loop) and `app/standalone.c` (the start from flash: watchdog, attempt bit, trail).
- `platform/bes3005/` owns the SoC: the memory map (`memory_map.h`, read by C, the linker scripts and Python), the peripheral addresses (`regs.h`), the codec DMA engine, ISPI, flash, the FPU, the boot switch (`boot/`) and the USB device glue around TinyUSB (`usb/`). `platform/bes3005/usb/headset.c` holds the headset controls.
- `boards/kz-t1/` owns the T1 wiring and policy: analog power-up, DRE, calibration, pads, key and LED. Keep assumed wiring out of SoC code.
- `sim/` runs the firmware on an emulated Cortex-M4 (Unicorn) with register models. `tests/` exercises host code. `tools/` holds the checks and the bench clients. Build products are disposable.
- One interrupt, no C runtime: the image's zeroed state is part of the image. USB (the DWC2 controller and TinyUSB with its class callbacks) runs from the USB interrupt, everything else from one polling loop; the loop brackets the data both share with `irq_save` (`platform/bes3005/irq.h`). The bench loader and the flash switch both jump to the image's first byte with a stack below it.

## Decisions

Record one decision per numbered file in docs/adr. Include context, decision, consequences and status. Preserve old decisions by linking their replacement. [Initial decision](docs/adr/0001-foundation.md).
