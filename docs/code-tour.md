# How to read the Koza code

A route for a first reading, from general to specific. Links point to functions, not
to lines: after the cleanup (moving the entry into `app/`, removing dead code)
files may move, function names will stay. Each step takes 20–40 minutes.

## What there is

The product is two programs:

1. **The switch** `platform/bes3005/boot/switch.c`. It lives in flash in
   slot B (0x2e000). At power-on it decides what to run: Koza or
   the stock firmware.
2. **The headset firmware**: the `headset_*` image, built by the
   `headset_image` function in `CMakeLists.txt`. It runs from RAM. Image variants
   differ only in `KOZA_*` flags: `headset_standalone` is written to
   flash, `headset_music`, `headset_soak_dry` and others are loaded by the bench.

All other ARM code in the repository is hardware bring-up stages (see "What
to skip").

## Memory map

RAM (160 KB from 0x20000000). Sources of truth: `platform/bes3005/usb/headset.ld`
and `platform/bes3005/boot/switch.ld`.

| Addresses | What is there |
|---|---|
| 0x20000000–0x20004fff | BES ROM and loaders, Koza does not touch them |
| 0x20005000–0x20005bff | switch code (copies itself here from flash) |
| 0x20005c00 | switch trail: why it chose Koza or stock |
| 0x20005c20–0x20005fff | switch stack |
| 0x20006000–0x200063ff | bench watchdog (only in a bench session) |
| 0x20006400–0x200077ff | `.entry`: the `koza_usb_main` entry and start/stop code |
| up to 0x2000a000 | Koza stack (grows down from 0x2000a000) |
| 0x2000a000–0x20011fff | code and constants (`.text`) |
| 0x20012000–0x2001201f | empty gap: the switch writes the trail here after checking the image |
| 0x20012020–0x20017fff | variables (`.data` with the zeros: there is no C runtime) |
| 0x20018000–0x2001f7ff | 32 ADC recording slots of 5 ms each (DMA), outside the image |
| 0x20020100–0x20023eff | spectral suppression state (`.work`), outside the image |
| 0x20026400–0x20026f1f | survives reset: diagnostics between runs |

Flash (512 KB): 0x00000 BES update loader; 0x04000 its data and the marker
0x5004 (BBBB means boot slot B); 0x06000 slot A, stock firmware; 0x2e000
slot B, the switch; 0x51000 Koza image with a 32-byte header
(`core/flash_image.h`); 0x7c000 settings; 0x7d000 codec calibration.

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
2. `headset.ld`: why `.entry` comes first and exactly at 0x20006400, why the zeros
   of variables are in the image.
3. `headset.c`: `koza_usb_main` → `run` → `serve`. In `koza_usb_main`
   first `cold_start` (only from flash: clocks, USB PHY, analog,
   `platform/bes3005/boot/cold.h`), then `port_begin`, `t1_begin`,
   `capture_init`, settings.
4. How a session ends: the end of `koza_usb_main`, `chip_reset` and the ATTEMPT bit
   (`boot.h`). Why the next start is Koza again.

Check yourself: what happens if you hold the key at power-on? If Koza
hangs at second 2?

## Step 3. The main loop

`serve` in `headset.c`: one pass polls everything in turn, there are no interrupts for
audio:

- `standalone`: feeds the watchdog, clears ATTEMPT after 3 s of health;
- `port_task`: TinyUSB (`port.c`: time and the link to the controller);
- `engine_poll`: codec DMA (`platform/bes3005/engine.c`);
- `inline_keys`: the in-line key (by the shape of the mic signal);
- `capture_poll`: recording to USB (`capture_pcm.c`);
- `filter`, `keys`, `media`, `settings_poll`: hum filter, the T1 key and
  transparency, media keys, saving settings.

Why the order `inline_keys` before `capture_poll` matters: see the comment there.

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

Hardware bring-up stages, not part of the product (their cleanup is planned):

- `app/main.c`, `app/probe.c`, `platform/cortex-m4/`: demo for Renode;
- `platform/bes3005/dma_*.c`, `output_probe.c`, `irq_window.c` —
  lab images for DMA and interrupts;
- `platform/bes3005/usb/enum*.c`, `usb/tone.c`, `capture_counter.c`,
  `bridge.c`: early USB stages (enumeration, tone, counter, bridge);
- `boards/kz-t1/eq_irq.c`, `eq_input.c`, `core/eq_demo.c`, `core/pcm.c`,
  `core/cadence.c`, `core/muted.c`, `core/tone.c`, `core/output.c`,
  `core/dac.c`, `core/continuity.c`: used only by these stages and
  their tests (check before removal).
