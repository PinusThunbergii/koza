# Running without the bench

Status: done and working on T1 since Dec 20 (steps 1–3 below). Code: the
switch `platform/bes3005/boot/switch.c`, the start from flash in Koza
`app/standalone.c`, the cold start `platform/bes3005/boot/cold.h`; addresses:
`platform/bes3005/memory_map.h`. The facts about booting and the layout are
collected in [codec-interface.md, section 10](codec-interface.md#10-standalone-boot-flash-layout-boot-mode-and-recovery-2026-12-19).

## Constraint

The chip's USB download loader opens only from running firmware: the firmware
sets the boot flag and restarts the chip. The chip has no download window of
its own at power-up, and USB download is disabled in eFuse (on reconnecting on
2026-12-19, `be57:0101` did not appear even for an instant). What remains is
UART through pin 6, which would mean opening the plug. So the first code from
flash must be small, must not change and must be able to bring back the
stock firmware on its own.

## Flash layout

Before Koza: 0x00000 update loader, 0x04000/0x05000 selection markers
(AAAA → A, BBBB → B), 0x06000 firmware A, 0x2e000 firmware B (both stock),
0x51000 free, 0x7d000 calibration, 0x7e000 factory data.

Now:

```mermaid
block-beta
  columns 1
  a["0x00000 update loader (unchanged)"]
  b["0x05000 marker BBBB: select B"]
  c["0x06000 firmware A: stock with the volume patch, fallback (unchanged)"]
  d["0x2e000 Koza switch: written once"]
  e["0x51000, 0x66000 two Koza image slots: header, number, CRC, code; updated"]
  g["0x7c000 Koza settings, one 4 KB sector"]
  f["0x7d000 calibration, factory data (unchanged)"]
  style d fill:#fde68a
  style e fill:#bbf7d0
```

The stock copy B in flash is lost. Its dump `flash-20261214-162909-512K.bin`
stays on the bench.

## What happens at power-up

```mermaid
flowchart TD
  power([Plug inserted]) --> rom[Chip ROM]
  rom --> ota[Update loader<br/>0x00000]
  ota --> mark{Marker 0x5004}
  mark -- "BBBB" --> sw[Koza switch<br/>slot B]
  mark -- "no marker" --> stockA

  sw --> key{Key held?}
  key -- yes --> stockA[Stock firmware A]
  key -- no --> wdt{Attempt bit 31<br/>still set?}
  wdt -- "yes: the last start<br/>did not become healthy" --> clear[Clear the bit] --> stockA
  wdt -- no --> crc{Koza image<br/>marker and CRC valid?}
  crc -- no --> stockA
  crc -- yes --> arm[Copy to RAM,<br/>arm the watchdog, set bit 31]
  arm --> koza[Koza: headset<br/>app/main.c]
  koza -- "3 s without errors,<br/>host configured USB" --> healthy[Clear bit 31<br/>app/standalone.c]

  koza -. "hung or no host for 10 s" .-> reset[Watchdog reset]
  koza -. "error or koza_ctl stock" .-> reset2[Set the bit, reset the chip]
  reset --> rom
  reset2 --> rom

  stockA --> usb[Ordinary stock headset<br/>the bench can enter the loader<br/>and rewrite flash]

  style sw fill:#fde68a
  style koza fill:#bbf7d0
  style stockA fill:#e5e7eb
```

Going back to stock: hold the key while you insert the plug. A starts, and
the bench, as now, enters the loader and restores the marker or rewrites
Koza.

## Order of work

Every flash write only after a separate consent.

```mermaid
flowchart LR
  s1["1. No flash<br/>switch and Koza image for flash;<br/>emulator; on T1 from RAM;<br/>Koza brings up the clocks and USB itself"]
  s2["2. Write without risk<br/>Koza at 0x51000, switch in B;<br/>markers still select A;<br/>from a RAM session a jump<br/>to the switch in flash"]
  s3["3. Risky step<br/>marker BBBB at 0x5004;<br/>Koza starts on its own"]
  s1 --> s2 --> s3
  style s1 fill:#bbf7d0
  style s2 fill:#fde68a
  style s3 fill:#fecaca
```

| Step | What can go wrong | What then |
|---|---|---|
| 1 | Koza does not bring up the clocks or USB from the cold state | Nothing: we run from RAM, after reconnecting it is stock |
| 2 | The write was interrupted | Markers select A, boot does not change, we repeat the write |
| 2 | The switch does not work from flash | Visible in the RAM session, boot does not change |
| 3 | The loader jumps somewhere other than we think, and the switch does not start | T1 does not boot; recovery only over UART, the plug must be opened |
| 3 | Koza hangs | Watchdog → switch → stock A |

## State

Step 1:
- Done: the switch (`platform/bes3005/boot/switch.c`), the image format
  (`core/flash_image.c`) and the packing of `build/koza_flash.bin`
  (`tools/flash_image.py`) with checks in the emulator (`sim/switch.py`).
- Done: the standalone Koza build (`KOZA_STANDALONE`). It feeds the watchdog,
  clears bit 31 after 3 s of clean operation, and at the end of a session or
  on an error sets bit 31 and restarts the chip into stock.
- On T1 from RAM: a session ran with the watchdog armed, and at the end the
  chip returned to stock on its own (journal bring-up.md).
- Not checked: starting Koza after the update loader, without the bench. For
  now Koza relies on the bench loader having set up the clocks, the USB PHY
  and the pins. If the host does not configure it within 10 s, the watchdog
  returns the chip to stock.

Step 2, Dec 19, with consent:
- Written: Koza from 0x51000; the switch at 0x2e000, in place of the first
  sector of the stock copy B. The markers and slot A are untouched, T1 is
  stock at power-up.
- The switch from flash, started from a RAM session, copies and starts Koza.
  It runs cleanly and declares itself healthy (journal bring-up.md).
- The switch's handover to stock was checked from the bench loader and on
  real starts.

Step 3, Dec 20, with consent: marker BBBB at 0x5004, the loader starts the
switch. The Koza cold start (`platform/bes3005/boot/cold.h`, `dcd_init` in
`usb/port.c`) enables the USB PLL and the system clock, configures ISPI, the
PHY bit, the USB core, and the PMU and codec words. On T1 after power-up Koza
came up on its own and ran for 38 s without errors (journal bring-up.md).

Now Koza starts when T1 powers up. Stock:
- `python3 tools/koza_ctl.py stock`: Koza ends the session, the chip restarts
  into stock for this power cycle;
- an error or no host for 10 s: the same on its own;
- the key held at power-up: checked on T1 on Dec 20;
- for good: `tools/flash.py boot-stock --yes` (marker 0x5004 → zeros, no
  erase).

Since Dec 22, flash writes go through `tools/flash.py`
([flashing.md](flashing.md)): two image slots, the switch starts the newest
intact one.

## Open questions

- **Slot entry address**: closed on Dec 19. The first 48 bytes of slots A and
  B were read: a 16-byte header, code from +0x10, as with the loader at
  address 0. The switch entry is now 0x0c02e010, and the jump to stock goes
  to 0x0c006011. At first I expected a 32-byte header, and such a switch
  would not have started from flash.
- **State after the update loader**: closed on Dec 20: register snapshots at
  the Koza entry, after the bench loader and after power-up (journal
  bring-up.md, hardware.md).
- **Key at power-up**: closed on Dec 20: a held key gives stock.
- **Boot register on BEST3005**: closed: a write lands 2 bits higher than it
  reads (T1, codec-interface.md section 10).
