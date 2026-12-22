# Writing Koza to flash

Tool: `tools/flash.py`. Koza itself writes to flash on a host command.
The host sends commands through HID feature report 7 (`platform/bes3005/usb/update.h`).
The bench is not needed for this.

```
cmake -B build && cmake --build build
python3 tools/flash.py status            # what is in flash; Koza must be running
python3 tools/flash.py update --yes      # new image through the running Koza
python3 tools/flash.py install --yes     # first install or repair, through the loader
python3 tools/flash.py ram               # koza_ram through the loader, no writing
python3 tools/flash.py boot-stock --yes  # stock firmware again at power-on
```

## Two paths

```mermaid
flowchart LR
  subgraph daily["update: regular update"]
    k1["Koza from flash"] -->|"report 7: erase, write, read"| s1["free image slot"]
  end
  subgraph full["install, boot-stock, ram"]
    any["Koza or stock"] -->|"request to enter the loader"| l["chip download loader be57:0101"]
    l -->|"load into RAM"| r["koza_ram"]
    r -->|"report 7"| all["slots, switch, marker"]
  end
```

- **`update`.** The running Koza writes the new image to the slot that does not hold the
  newest image. Audio is not interrupted. Then the T1 restarts and
  the switch starts the new image. Koza started from flash can write
  only the image slots.
- **`install`.** The tool asks the running firmware to restart the chip into the
  download loader:
  - Koza gets command 5 of report 7;
  - the stock firmware gets the vendor request `FW_UPDATE`, then `SYS_REBOOT`;
  - Koza without report 7 first goes to the stock firmware on a `stock` request.

  Then the tool loads `build/koza_ram.bin` into RAM through the loader.
  `koza_ram` can also write the switch and the slot B marker. Each step
  is skipped if flash already holds the same.

## What is in flash

| Offset | What | Who writes |
|---|---|---|
| 0x00000 | BES update loader | nobody: the firmware refuses |
| 0x05000 | marker: BBBB at 0x5004 — start slot B | only `koza_ram` |
| 0x06000 | slot A, stock firmware | nobody |
| 0x2e000 | switch (one sector) | only `koza_ram` |
| 0x51000 | image slot 0, 0x15000 bytes | any Koza |
| 0x66000 | image slot 1, 0x15000 bytes | any Koza |
| 0x7c000 | settings | only Koza's own settings write |
| 0x7d000 | codec calibration, factory data | nobody |

The bounds are checked by the firmware (`platform/bes3005/flash_area.h`, test
`tests/flash_area_test.c`), not by the host.

## Image and slot selection

A version 2 header takes 36 bytes (`core/flash_image.h`). It holds a number
that grows with each write. A version 1 header (32 bytes, no number)
reads as number 0.

The switch reads both slots and first tries the one with an intact
header and the higher number. If its code fails the CRC, it takes the other one.
If neither is usable, the stock firmware starts (`sim/switch.py`).

`flash.py` writes to the slot the switch would not choose. The exception is
a corrupt chosen slot: then it writes to that one. Write order:
1. erase the slot;
2. write the code and read it back;
3. write the header last.

Until the header is there, the slot is empty to the switch. If the write is cut off,
the previous image starts.

For the switch, the first page with the magic 0xBE57EC1C is written last. The risk
window is the time between erasing the sector and writing this page, about 0.1 s.
If power is lost exactly then, with BBBB the update loader has nothing to
start in slot B. What it does in this case has not been tested.

## Loader protocol

The facts are collected in [codec-interface.md, section 10](codec-interface.md#10-standalone-boot-flash-layout-boot-mode-and-recovery-2026-12-19).
The frame and checksum are described in the public bestool notes
(github.com/Ralim/bestool, MIT). The rest was measured on the T1 with the bench.
`koza_ram` enters through `koza_loader_entry` (`app/loader_entry.c`). It sets
its own stack, disables interrupts and the loader's SysTick and starts the session. When
the session ends, the chip restarts.

## Tested on the T1

- Dec 22: `flash.py ram` from Koza without report 7, nothing written:
  - Koza went to the stock firmware;
  - the stock firmware went to the loader on `FW_UPDATE`;
  - `koza_ram` loaded and ran cleanly (0 errors, 0 underruns);
  - flash read through report 7: slot 0 holds a version 1 image, intact;
    slot 1 is empty; the switch differs from `build/switch.bin`; marker BBBB.
