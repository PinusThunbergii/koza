# How to read the Koza code

A route for a first reading, from general to specific. Links point to functions, not
not on lines. Each step takes 20–40 minutes.

## What there is

The product is two programs:

1. **The switch** `platform/bes3005/boot/switch.c`. It lives in flash in
   slot B (0x2e000). At power-on it decides what to run: Koza or
   the stock firmware.
2. **Headset firmware**, built by the `koza_image` function in
   `CMakeLists.txt` in two variants. It runs from RAM. `koza` is written to
   flash (`build/koza_flash.bin`) and starts through the switch; `koza_ram`
   is loaded by the bench. The only difference is the flags `KOZA_STANDALONE` and
   `KOZA_SETTINGS`.

There is no other ARM code in the repository: the lab images and the hardware
hardware bring-up were removed on Dec 22 and are in the tags `lab-2026-12-22` and `lab-images-2026-12-22`.

## Memory map

RAM (160 KB from 0x20000000). The source of truth is `platform/bes3005/memory_map.h`:
it is read by C, both linker scripts (`usb/headset.lds`, `boot/switch.lds`,
through the preprocessor) and Python (`tools/memory_map.py`). The linker checks
that the regions do not overlap and that the stack keeps at least 8 KB.

| Addresses | What is there |
|---|---|
| 0x20000000–0x20004fff | BES ROM and loaders, Koza does not touch them |
| 0x20005000–0x20005bff | switch code (copies itself here from flash) |
| 0x20005c00 | switch trail: why it chose Koza or stock |
| 0x20005c20–0x20005fff | switch stack |
| 0x20006000–0x200063ff | bench watchdog (only in a bench session) |
| 0x20006400–0x200077ff | `.entry`: the `koza_usb_main` entry and start/stop code |
| 0x20007800–0x20009fff | Koza stack (grows down from 0x2000a000) |
| 0x2000a000–0x20011fff | code and constants (`.text`) |
| 0x20012000–0x2001201f | empty gap: the switch writes the trail here after checking the image |
| 0x20012020–0x20017fff | variables (`.data` with the zeros: there is no C runtime) |
| 0x20018000–0x2001f7ff | 32 ADC recording slots of 5 ms each (DMA), outside the image |
| 0x2001fff0, 0x20023f00, 0x20026f00 | copies of the switch trail, 32 bytes each |
| 0x20020100–0x20023eff | spectral suppression state (`.work`), outside the image |
| 0x20026c00–0x20026ea3 | Koza trail from flash: start stage and final report |
| 0x20026400–0x20026f1f | survives the stock firmware start: diagnostics between starts |

Flash (512 KB): 0x00000 BES update loader; 0x04000 its data and the marker
0x5004 (BBBB means boot slot B); 0x06000 slot A, stock firmware; 0x2e000
slot B, switch; 0x51000 and 0x66000 two Koza image slots
(`core/flash_image.h`, [flashing.md](flashing.md)); 0x7c000 settings;
0x7d000 codec calibration.

## Step 1. The big picture

- `ARCHITECTURE.md`: layers: `core/` pure logic without registers, `boards/`
  the T1 board, `platform/` the BES3005 chip, `sim/` and `tests/` checks.
- `docs/firmware.md`: what the firmware does and why.
- `docs/standalone-boot.md`: the power-on start scheme.

A question for yourself: why is there not a single register address in `core/`?

## Step 2. Startup

Why there is no ordinary `main()`: on T1 reset always goes to the BES ROM and loader.
Koza gets control by a jump to address 0x20006400, no vector table
is needed. Read in order:

1. `switch.c`: `koza_switch` (own stack, copies itself to RAM) → `switch_main`
   (key, ATTEMPT bit, image copy, CRC) → `switch_decide` in
   `core/flash_image.c` → `jump`.
2. `usb/headset.lds`: why `.entry` comes first and exactly at 0x20006400, why
   the zeros of variables are in the image, what the `ASSERT`s at the end check.
3. `app/main.c`: the file header (who calls it and with what stack), then
   `koza_usb_main` → `session` → `run` → `serve`. In `session`, first
   `fpu_enable` and `standalone_begin` (flash only: clocks, USB PHY,
   analog — `app/standalone.c` and `platform/bes3005/boot/cold.h`), then
   `port_begin`, `t1_begin`, `headset_begin` (recording, noise, settings).
4. How a session ends: the end of `session`, `standalone_end` (trail, the
   ATTEMPT bit, `chip_reset`, `boot.h`). Why the next start is Koza again.

Check yourself: what happens if you hold the key at power-on? If Koza
hangs at second 2?

## Step 3. The main loop

`serve` in `app/main.c` — one pass polls everything in turn, there are no interrupts
for audio:

- `standalone_tick` — feeds the watchdog, clears ATTEMPT after 3 s of health;
- `port_task` — TinyUSB (`usb/port.c` — time and the link to the controller);
- `engine_poll`: codec DMA (`platform/bes3005/engine.c`);
- `headset_inline_keys` — the in-line key (from the shape of the mic signal);
- `capture_poll` — recording to USB (`usb/capture_pcm.c`);
- `headset_controls` in `usb/headset.c` — hum filter (`filter`), the T1 key and
  transparency (`keys`), media keys (`media`), saving settings
  (`settings_poll`).

Why the order `headset_inline_keys` before `capture_poll` matters is explained in a
comment right there.

## Step 4. Audio to the headphones

USB → `duplex.c` (UAC2 class, TinyUSB handlers; volume in `speaker.c`)
→ `engine_play` → `render` and the TX DMA chain in `engine.c` → codec DAC.
Rate matching to the host: `adjust_tx` and `core/tx_rate.h`. In detail:
`docs/playback-path.md`.

## Step 5. Audio from the mic

Codec ADC → RX DMA into slots at 0x20018000 (`rx_node`, `capture_active_block`,
`capture_slot` in `engine.c`) → `capture_poll` in `capture_pcm.c` → packets of
1 ms to USB. Along the way: volume (`core/mic_pcm.h`), gate
(`core/noise_gate.c`) or spectral suppression (`ns_work` →
`core/spectral_ns.c` → `core/rfft.c`), muting on a key press.

## Step 6. Control

HID reports in `duplex.c` (`tud_hid_get_report_cb`, `tud_hid_set_report_cb`):
1 media, 2 equalizer, 3 transparency, 4 diagnostics, 5 hum, 6 noise. From the
host they are driven by `tools/koza_ctl.py`. Settings in flash:
`core/settings.c` (record format) and `platform/bes3005/flash.c` (sector erase and
write).

## Step 7. Board and codec

- `boards/kz-t1/analog.c`: turning the analog part on and off
  (`t1_analog_begin`, `t1_gate`) through the internal bus `platform/bes3005/ispi.c`;
- `dre.c`, `calibration.c`: DAC gain and calibration from flash;
- `pads.c`, `io.c`: LED and key;
- register facts: `docs/codec-interface.md` and `docs/hardware.md`.

## Step 8. Logic and its tests

Read any module `core/X.c` together with `tests/X_test.c`: the test shows
what the module promises. Start with the small ones: `gesture`, `mic_key`,
`sidetone_guard`, `noise_gate`, then `settings`, `spectral_ns`.

## Step 9. How it is checked

- `./tools/check.sh`: everything without hardware: tests on the host, image builds,
  the simulator.
- `sim/headset.py`: the whole firmware image in the Unicorn emulator with a model of the
  codec and USB (`sim/headset_port.c`). Each check there is a scenario of one
  function, and it reads well as documentation.
- `sim/switch.py`: the switch with a model of flash and the key.
- Runs on T1 go through the bench (not in this repository); results are in
  `docs/journal/`.

## What to skip on first reading

- `platform/bes3005/usb/ep0_status.inc` and the TinyUSB edits in `third_party/tinyusb-patches/`
  — DWC2 driver patches, needed only for low-level USB work;
- `KOZA_HEADSET_LATENCY`, `KOZA_HEADSET_AB`, `KOZA_HEADSET_MEMTEST`,
  `KOZA_INLINE_NO_MUTE`, `KOZA_HEADSET_PEEK` — diagnostic builds for the
  bench;
- `KOZA_USB_CAPTURE_STATS` and `capture_stats.c` — counters only for host
  tests.
