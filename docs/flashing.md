# Writing Koza to flash

Tool: `tools/flash.py`. Koza itself writes flash on a command from the host.
The host sends the commands through HID feature report 7
(`platform/bes3005/usb/update.h`). The bench is not needed for this.

```
cmake -B build && cmake --build build
python3 tools/flash.py status            # what is in flash; Koza must be running
python3 tools/flash.py update --yes      # new image through the running Koza
python3 tools/flash.py install --yes     # first install or repair, through the loader
python3 tools/flash.py ram               # koza_ram through the loader, no write
python3 tools/flash.py boot-stock --yes  # stock again at power-up
```

## Two paths

```mermaid
flowchart LR
  subgraph daily["update: ordinary update"]
    k1["Koza from flash"] -->|"report 7: erase, write, read"| s1["free image slot"]
  end
  subgraph full["install, boot-stock, ram"]
    any["Koza or stock"] -->|"request to enter the loader"| l["chip download loader be57:0101"]
    l -->|"load into RAM"| r["koza_ram"]
    r -->|"report 7"| all["slots, switch, marker"]
  end
```

- **`update`.** The running Koza writes the new image to the slot that does
  not hold the newest image. Audio is not interrupted: each operation takes
  several passes of the main loop, and the check of an erased sector goes 16
  words per pass. Then T1 restarts and the switch starts the new image. Koza
  started from flash can write only the image slots.
- **`install`.** The tool asks the running firmware to restart the chip into
  the loader:
  - Koza gets command 5 of report 7;
  - the stock firmware gets the vendor request `FW_UPDATE`, then `SYS_REBOOT`;
  - Koza without report 7 first goes to stock on the `stock` request.

  Then the tool loads `build/koza_ram.bin` into RAM through the loader.
  `koza_ram` can also write the switch and the slot B marker. Each step is
  skipped if flash already holds the same thing.

## What is in flash

| Offset | What | Who writes it |
|---|---|---|
| 0x00000 | BES update loader | nobody: the firmware refuses |
| 0x05000 | marker: BBBB at 0x5004 means start slot B | only `koza_ram` |
| 0x06000 | slot A, stock firmware | nobody |
| 0x2e000 | switch (one sector) | only `koza_ram` |
| 0x51000 | image slot 0, 0x15000 bytes | any Koza |
| 0x66000 | image slot 1, 0x15000 bytes | any Koza |
| 0x7c000 | settings | only Koza's own settings write |
| 0x7d000 | codec calibration, factory data | nobody |

The bounds are checked by the firmware (`platform/bes3005/flash_area.h`, test
`tests/flash_area_test.c`), not by the host.

## Image and slot choice

A version 2 header takes 36 bytes (`core/flash_image.h`). It holds a number
that grows with every write. A version 1 header (32 bytes, no number) reads
as number 0.

The switch reads both slots and first tries the one with an intact header and
the higher number. If the code in it fails the CRC, it takes the other one. If
neither is usable, stock starts (`sim/switch.py`).

`flash.py` writes to the slot the switch would not choose. The exception is
when the chosen slot is corrupt: then it writes to that one. Write order:
1. erase the slot;
2. write the code and read it back;
3. write the header last.

As long as there is no header, the slot is empty for the switch. If the write
breaks off, the previous image starts.

For the switch, the first page with the magic 0xBE57EC1C is written last. The
risk window is the time between the sector erase and the write of this page,
about 0.1 s. If power is lost exactly then, with BBBB the update loader has
nothing to start in slot B. What it does in that case is not checked.

## Loader protocol

The facts are collected in [codec-interface.md, section 10](codec-interface.md#10-standalone-boot-flash-layout-boot-mode-and-recovery-2026-12-19).
The frame and the checksum are described in the public bestool notes
(github.com/Ralim/bestool, MIT). The rest was measured on T1 by the bench.
`koza_ram` enters through `koza_loader_entry` (`app/loader_entry.c`). It sets
its own stack, disables interrupts and the loader's SysTick, and starts the
session. When the session ends, the chip restarts.

## Restart

RESTART and LOADER end the session like an ordinary request: first audio, the
codec and the pins are shut down, then the chip is reset. The first version
reset the chip on the fly, and the next start failed in the analog part.
While update commands are coming, Koza keeps USB up even if audio did not
come up.

After a Koza session the mic power in the PMU stays off (0x29 = 0x0014,
0x2a = 0x0000). Only a start of the stock firmware can restore
0x016e/0x0164. So `t1_analog_begin` accepts both states at start. Before,
between Koza sessions either the stock firmware always started or power was
cycled, and the problem did not show.

## Checked on T1

- Dec 22: `flash.py ram` from Koza without report 7, nothing written:
  - Koza went to stock;
  - stock entered the loader on `FW_UPDATE`;
  - `koza_ram` loaded and ran cleanly (0 errors, 0 underruns);
  - flash read through report 7: slot 0 holds a version 1 image, intact;
    slot 1 is empty; the switch differs from `build/switch.bin`; marker BBBB.
- Dec 22, with consent:
  - `install`: switch `31a9f7ffc849` written at 0x2e000 and read back.
  - The first attempts to write the image broke off:
    - checking an erased sector in one pass (4 KB past the cache) stopped the
      audio DMA chains;
    - `koza_ram`, started after the Koza → loader handover, did not bring up
      the analog part (errors 31 and 32) and restarted the chip after 2.5 s.

    Both places are fixed, see "Restart".
  - `install`: image `348c347c9489` with number 2 into slot 0, then a
    restart. Koza from slot 0 started on its own: 0 errors, saved settings in
    place.
  - `update` from this Koza: the same image with number 3 into slot 1, then a
    restart. Slot 1 started, cleanly.
  - `ram` from Koza in flash: `koza_ram` through the loader, audio plays, 0
    errors.
