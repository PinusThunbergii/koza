# Running without the bench

Status: done and working on the T1 since Dec 20 (steps 1–3 below). Code: switch
`platform/bes3005/boot/switch.c`, start from flash in Koza `app/standalone.c`,
cold start `platform/bes3005/boot/cold.h`; addresses:
`platform/bes3005/memory_map.h`. The facts about boot and layout are collected in [codec-interface.md, section 10](codec-interface.md#10-standalone-boot-flash-layout-boot-mode-and-recovery-2026-12-19).

## Constraint

The chip's USB download loader opens only from running firmware: it sets
the download flag and restarts the chip. The chip has no download window of its own at power-on;
USB download is disabled in eFuse (on reconnect on 2026-12-19
`be57:0101` did not appear even for a moment). What remains is UART through pin 6, which
means opening the plug. So the first code from flash must be small,
never change and be able to restore the stock firmware by itself.

## Flash layout

Before Koza: 0x00000 update loader, 0x04000/0x05000 selection markers
(AAAA → A, BBBB → B), 0x06000 firmware A, 0x2e000 firmware B (both
stock), 0x51000 free, 0x7d000 calibration, 0x7e000 factory data.

Now:

```mermaid
block-beta
  columns 1
  a["0x00000 update loader (unchanged)"]
  b["0x05000 marker BBBB — select B"]
  c["0x06000 firmware A — stock with volume patch, fallback (unchanged)"]
  d["0x2e000 Koza switch — written once"]
  e["0x51000, 0x66000 two Koza image slots — header, number, CRC, code; updated"]
  g["0x7c000 Koza settings, one 4 KB sector"]
  f["0x7d000 calibration, factory data (unchanged)"]
  style d fill:#fde68a
  style e fill:#bbf7d0
```

The stock copy B in flash is lost. Its dump `flash-20261214-162909-512K.bin`
stays on the bench.

## What happens at power-on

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
  wdt -- "yes: last start<br/>did not become healthy" --> clear[Clear bit] --> stockA
  wdt -- no --> crc{Koza image<br/>marker and CRC valid?}
  crc -- no --> stockA
  crc -- yes --> arm[Copy to RAM,<br/>arm watchdog, set bit 31]
  arm --> koza[Koza: headset<br/>app/main.c]
  koza -- "3 s without errors,<br/>host configured USB" --> healthy[Clear bit 31<br/>app/standalone.c]

  koza -. "hung or no host for 10 s" .-> reset[Watchdog reset]
  koza -. "error or koza_ctl stock" .-> reset2[Set bit, chip reset]
  reset --> rom
  reset2 --> rom

  stockA --> usb[Normal stock headset<br/>the bench can enter the download loader<br/>and rewrite flash]

  style sw fill:#fde68a
  style koza fill:#bbf7d0
  style stockA fill:#e5e7eb
```

Return to stock: hold the key while inserting the plug. A starts, and
the bench, as now, enters the download loader and restores the marker or rewrites Koza.

## Order of work

Every flash write happens only after separate consent.

```mermaid
flowchart LR
  s1["1. No flash<br/>switch and Koza image for flash;<br/>simulation; on T1 from RAM;<br/>Koza brings up clocks and USB itself"]
  s2["2. Write without risk<br/>Koza at 0x51000, switch in B;<br/>markers still select A;<br/>from a RAM session jump<br/>to the switch in flash"]
  s3["3. Risky step<br/>marker BBBB at 0x5004;<br/>Koza starts by itself"]
  s1 --> s2 --> s3
  style s1 fill:#bbf7d0
  style s2 fill:#fde68a
  style s3 fill:#fecaca
```

| Step | What can go wrong | What then |
|---|---|---|
| 1 | Koza does not bring up clocks or USB from a cold state | Nothing: we run from RAM, after reconnect it is stock |
| 2 | The write was interrupted | Markers select A, boot does not change, we repeat the write |
| 2 | The switch does not work from flash | Visible in the RAM session, boot does not change |
| 3 | The loader jumps somewhere other than we think, and the switch does not start | T1 does not boot; recovery only over UART, the plug must be opened |
| 3 | Koza hangs | Watchdog → switch → stock A |

## Status

Step 1:
- Done: the switch (`platform/bes3005/boot/switch.c`), the image format
  (`core/flash_image.c`) and packing of `build/koza_flash.bin`
  (`tools/flash_image.py`) with checks in simulation (`sim/switch.py`).
- Done: the standalone Koza build (`KOZA_STANDALONE`). It feeds
  the watchdog, clears bit 31 after 3 s of clean running, and at the end of a session
  or on error sets bit 31 and restarts the chip into stock.
- On T1 from RAM: the session ran with the watchdog armed; at the end the chip
  returned to stock by itself (log bring-up.md).
- Not checked: starting Koza after the update loader, without the bench. Currently
  Koza relies on the bench's download loader having set up clocks, USB PHY and pins.
  If the host does not configure it within 10 s, the watchdog returns the chip to stock.

Step 2, Dec 19, with consent:
- Written: Koza from 0x51000; the switch at 0x2e000, in place of the first sector
  of stock copy B. Markers and slot A untouched; T1 at power-on is stock.
- The switch in flash, started from a RAM session, copies and starts
  Koza. It runs cleanly and marks itself healthy (log bring-up.md).
- The switch's transition into stock is checked from the bench loader and on
  real starts.

Step 3, Dec 20, with consent: marker BBBB at 0x5004, the loader starts
the switch. Koza's cold start (`platform/bes3005/boot/cold.h`,
`dcd_init` in `usb/port.c`) enables USB PLL and the system clock, configures
ISPI, the PHY bit, the USB core, PMU and codec words. On T1 after power-on
Koza came up by itself and ran 38 s without errors (log bring-up.md).

Now Koza starts at T1 power-on. Stock:
- `python3 tools/koza_ctl.py stock` — Koza ends the session, the chip
  restarts into stock for this power cycle;
- an error or no host for 10 s — the same, by itself;
- key held at power-on — checked on T1 Dec 20;
- permanently: `tools/flash.py boot-stock --yes` (marker 0x5004 → zeros, no
  erase).

Since Dec 22, writing to flash is done by `tools/flash.py` ([flashing.md](flashing.md)):
two image slots, the switch starts the newest intact one.

## Open questions

- **Slot entry address** — closed Dec 19. The first 48 bytes of slots A
  and B were read: a 16-byte header, code from +0x10, as with the loader at address 0. The switch
  entry is now 0x0c02e010, and the jump into stock is to 0x0c006011.
  At first I assumed a 32-byte header, and such a switch would not have
  started from flash.
- **State after the update loader** — closed Dec 20: snapshots
  of registers on entry to Koza, after the bench loader and after
  power-on (log bring-up.md, hardware.md).
- **Key at power-on** — closed Dec 20: a held key gives stock.
- **Boot register on BEST3005** — closed: a write lands 2 bits higher
  than it reads (T1, codec-interface.md section 10).
