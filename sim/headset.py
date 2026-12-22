"""Run the linked koza-headset session on one synthetic board.

The image is built from platform/bes3005/usb/headset.c with headset.lds, the
real engine, ISPI and analog drivers and the capture path, and USB stand-ins
from sim/headset_port.c. The board combines the ISPI model of sim/analog.py
with the codec and DMA model of sim/engine.py. It checks a 1.5 s session end
to end: start order, RX blocks reaching the capture path, the final
reconnect, and the loader state afterwards. No T1 and no USB host.
"""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from unicorn import UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_SP

import analog
import engine

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from memory_map import MEM  # noqa: E402

ENTRY = MEM["MEM_ENTRY"]
STACK = MEM["MEM_STACK_TOP"]
DONE = 0x444f4e45
GPIO, PADS = 0x40001000, 0x4000d000


def build(*flags, session=1500, spectral=False):
    with tempfile.TemporaryDirectory() as tmp:
        elf = Path(tmp) / "headset.elf"
        usb = "platform/bes3005/usb"
        script = Path(tmp) / "headset.ld"
        subprocess.run(["arm-none-eabi-gcc", "-E", "-P", "-x", "c", "-Iplatform/bes3005",
                        f"{usb}/headset.lds", "-o", script], cwd=ROOT, check=True)
        # The spectral suppression needs the FPU; softfp keeps the calling
        # convention, as the firmware build does for its two files.
        fpu = (["-mfloat-abi=softfp", "-mfpu=fpv4-sp-d16", "-DKOZA_SPECTRAL_NS"] if spectral
               else ["-mfloat-abi=soft"])
        extra = ["core/spectral_ns.c", "core/rfft.c"] if spectral else []
        subprocess.run(["arm-none-eabi-gcc", "-std=c17", "-Os", "-mcpu=cortex-m4", "-mthumb",
                        *fpu, "-ffreestanding", "-nostdlib", "-Wall", "-Wextra",
                        "-Werror", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                        "-DKOZA_USB_CAPTURE_HW_RATE", f"-DKOZA_SESSION_MS={session}u", f"-I{usb}",
                        analog.UNIT_CRC, *flags,
                        "-Iboards/kz-t1", "-Icore", f"-T{script}",
                        "app/main.c", "app/standalone.c",
                        f"{usb}/headset.c", f"{usb}/capture_pcm.c", "sim/headset_port.c",
                        "platform/bes3005/engine.c", "platform/bes3005/ispi.c",
                        "boards/kz-t1/analog.c", "boards/kz-t1/dre.c",
                        "boards/kz-t1/calibration.c", "core/volume.c", "core/button.c",
                        "core/gesture.c", "core/mic_filter.c", "core/mic_key.c", "core/sidetone_guard.c", "core/noise_gate.c", "boards/kz-t1/pads.c",
                        "boards/kz-t1/io.c", *extra, "-lc", "-lgcc", "-o", elf],
                       cwd=ROOT, check=True)
        sections = subprocess.check_output(["arm-none-eabi-objdump", "-h", elf], text=True)
        assert ".entry" in sections
        binary = Path(tmp) / "headset.bin"
        subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", elf, binary], check=True)
        symbols = {}
        for line in subprocess.check_output(["arm-none-eabi-nm", elf], text=True).splitlines():
            fields = line.split()
            if len(fields) == 3:
                symbols[fields[2]] = int(fields[0], 16)
        return binary.read_bytes(), symbols


class Board(engine.Board):
    def __init__(self, image):
        code, symbols = image
        super().__init__((b"", symbols))
        cpu = self.cpu
        cpu.mem_write(ENTRY, code)
        cpu.mem_map(analog.ISPI, 4096)
        # System control space: the spectral build sets CPACR (0xE000ED88).
        # Unicorn runs FPU instructions whatever it holds.
        cpu.mem_map(0xE000E000, 4096)
        # Loader pad state: key GPIO4 without pull-up, LEDs off (docs/hardware.md).
        cpu.mem_map(GPIO, 4096)
        cpu.mem_map(PADS, 4096)
        for address, value in {PADS + 4: 0xffffff, PADS + 8: 0x3f, PADS + 0x2c: 0xc0}.items():
            self.put(address, value)
        self.presses = []
        self.set_key()
        cpu.mem_map(analog.RECORD, 4096)
        cpu.mem_write(analog.RECORD, analog.UNIT_RECORD)
        for offset, value in analog.DRE_LOADER.items():
            self.put(engine.CODEC + offset, value)
        # The analog model shares this CPU; only its ISPI hooks are installed.
        a = self.analog = analog.Board.__new__(analog.Board)
        a.cpu = cpu
        for address, value in {analog.CR0: 0x180300, analog.CR1: analog.PHY, analog.SR: 7,
                               analog.CPSR: 2, analog.RIS: 0xa}.items():
            a.put(address, value)
        a.pmu = {0x29: 0x016e, 0x2a: 0x0164}
        a.pages = [dict(analog.PAGE0), dict(analog.PAGE1)]
        a.page = 0
        a.writes = []
        a.stuck = None
        a.full = False
        a.noop = False
        a.pending = 0x1234
        cpu.hook_add(UC_HOOK_MEM_WRITE, a.on_write, begin=analog.ISPI, end=analog.ISPI + 4095)
        cpu.hook_add(UC_HOOK_MEM_READ, self.on_ispi_read, begin=analog.ISPI,
                     end=analog.ISPI + 4095)

    def on_ispi_read(self, cpu, access, address, size, value, data):
        if address == analog.DR:
            self.analog.on_read(cpu, access, address, size, value, data)

    halt_after = None

    def set_key(self):
        down = any(a <= self.ms < b for a, b in self.presses)
        self.put(GPIO + 0x50, 0x1c0 if down else 0x1d0)

    def pads_idle(self):
        return [self.get(a) for a in (GPIO, GPIO + 4, PADS + 4, PADS + 8, PADS + 0x2c,
                                      PADS + 0x30)] == [0, 0, 0xffffff, 0x3f, 0xc0, 0]

    def advance(self, ticks):
        self.set_key()
        if self.halt_after is not None and self.ms >= self.halt_after:
            self.halt = True
        super().advance(ticks)

    def word(self, name, index=0):
        return self.get(self.symbols[name] + 4*index)

    def session(self):
        cpu = self.cpu
        cpu.reg_write(UC_ARM_REG_SP, STACK)
        cpu.reg_write(UC_ARM_REG_LR, engine.STOP | 1)
        cpu.emu_start(ENTRY | 1, engine.STOP, count=400_000_000)
        assert cpu.reg_read(UC_ARM_REG_PC) == engine.STOP


def main():
    board = Board(build())
    board.session()
    report = [board.word("koza_report", i) for i in range(20)]
    magic, fault, afault, usb, ms, loops, variant, rx, tx, under, dropped, rates, fifo, step, howl, last_underrun, taps, media, level, done = report
    assert magic == 0x4b5a4853 and done == DONE, report
    assert (fault, afault, usb) == (0, 0, 0), report
    assert 1500 <= ms < 1600 and loops > 1000, report
    # The first 250 ms go to the USB detach before the engine starts.
    assert rx >= 1160 // engine.CAPTURE_MS and tx >= 1200 and dropped == 0, report
    # Each RX block of CAPTURE_MS becomes CAPTURE_MS USB packets of 48 samples.
    blocks = board.word("sim_blocks")
    assert blocks >= engine.CAPTURE_MS * (rx - 120 // engine.CAPTURE_MS), (blocks, rx)
    assert (board.word("sim_connects"), board.word("sim_disconnects")) == (1, 2)
    board.baseline()
    board.analog.loader_state(0)
    writes = [w for w in board.analog.writes if w[2] == 0x86]
    assert all(value == 0x8c00 for *_, value in writes), writes
    expected = [w for w in analog.EXPECTED if w[2:] not in ((0x86, 0x8c10),)]
    gate_closes = [i for i, w in enumerate(expected) if w[2:] == (0x86, 0x8c00)]
    # The gate never opened, so t1_gate(false) writes nothing in t1_analog_end.
    del expected[gate_closes[1]]
    assert board.analog.writes == expected, board.analog.writes
    print(f"PASS headset session {ms} ms: rx {rx} blocks, tx {tx} blocks, "
          f"{blocks} capture packets, gate closed, loader state restored")


    # A failed analog start: no audio, the fault is served, nothing is left on.
    board = Board(build())
    board.analog.pmu = {0x29: 0x0000, 0x2a: 0x0164}
    board.session()
    report = [board.word("koza_report", i) for i in range(20)]
    assert report[1:4] == [0, 32, 0] and report[7] == 0 and report[19] == DONE, report
    assert board.word("sim_blocks") == 0
    assert (board.word("sim_connects"), board.word("sim_disconnects")) == (1, 2)
    board.baseline()
    print("PASS headset reports an analog start fault (32) and leaves the codec idle")

    # DMA stops moving mid-session: the engine faults, the session ends early.
    board = Board(build())
    board.halt_after = 500
    board.session()
    report = [board.word("koza_report", i) for i in range(20)]
    assert report[1:4] == [67, 0, 0] and report[4] < 1000 and report[19] == DONE, report
    board.baseline()
    board.analog.loader_state(0)
    print(f"PASS headset ends at {report[4]} ms on a stalled DMA (67), loader state restored")


    # M2: output build. DRE words on, the gate opens after 200 ms of clean
    # running and closes before the DMA stops, sidetone from channel 0.
    board = Board(build("-DKOZA_HEADSET_OUTPUT"))
    adc = []
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda *a: adc.append(a[4]) if a[2] == engine.ADC else None,
                       begin=engine.ADC, end=engine.ADC + 3)
    board.session()
    report = [board.word("koza_report", i) for i in range(20)]
    assert report[1:4] == [0, 0, 0] and report[19] == DONE, report
    gate = [w[3] for w in board.analog.writes if w[2] == 0x86]
    assert gate[:2] == [0x8c00, 0x8c10] and gate[2] == 0x8c00, gate
    assert 0x1067 in adc, [hex(v) for v in adc]
    board.baseline()
    board.analog.loader_state(0)
    print("PASS headset output session: DRE on, gate opened after 200 ms and closed, "
          "sidetone +12 dB, loader state restored")


    # Transparency: three key taps step the sidetone +12 -> +18 dB -> off ->
    # +6 dB, the LED follows, and the pads return to the loader state at the
    # end. Then a double press sends Play/Pause and a hold Next Track, each
    # with a release.
    board = Board(build("-DKOZA_HEADSET_OUTPUT", session=6000))
    board.presses = [(300, 380), (800, 880), (1300, 1380), (1800, 1860), (1940, 2000), (2400, 3100),
                     (3400, 5700)]
    adc = []
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda *a: adc.append(a[4]) if a[2] == engine.ADC else None,
                       begin=engine.ADC, end=engine.ADC + 3)
    leds = []
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda *a: leds.append(a[4] & 0xe) if a[2] == GPIO else None,
                       begin=GPIO, end=GPIO + 3)
    board.session()
    report = [board.word("koza_report", i) for i in range(20)]
    assert report[1:4] == [0, 0, 0] and report[16:19] == [3, 0x101, 1] and report[19] == DONE, report
    # Press then release for each: 0xcd, 0, 0xb5, 0 as four 16-bit reports.
    media = [board.word("sim_media", i) for i in range(2)]
    assert media == [0xcd, 0xb5] and board.word("sim_media_count", 0) == 4, [hex(v) for v in media]
    # The last press, held past 2 s, selects the next preset and sends nothing.
    assert board.word("sim_eq", 0) == 1, board.word("sim_eq", 0)
    levels = [v for v in adc if v in (0x10ff, 0x107f, 0x1067, 0x104f)]
    assert levels == [0x1067, 0x104f, 0x10ff, 0x107f], [hex(v) for v in adc]
    # Green at start, red, off, blue; the last write turns the LEDs off.
    changes = [v for i, v in enumerate(leds) if i == 0 or v != leds[i - 1]]
    assert changes == [4, 8, 0, 2, 0], leds
    assert board.pads_idle()
    board.baseline()
    board.analog.loader_state(0)
    print("PASS headset key taps step the sidetone +12 -> +18 dB -> off -> +6 dB, LED follows, pads restored;"
          " double press sends Play/Pause, hold Next Track, long hold the next preset")

    # USB volume: muted until the host sets it, then the DAC gain follows,
    # capped at the ceiling (1704, -7.6 dB).
    board = Board(build("-DKOZA_HEADSET_OUTPUT", "-DKOZA_USB_MIXER"))
    board.put(board.symbols["sim_volume_at"], 500)
    board.put(board.symbols["sim_volume_q15"], 32768)
    gains = []
    gain0 = engine.CODEC + 0x90
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda *a: gains.append(a[4]) if a[2] == gain0 else None,
                       begin=gain0, end=gain0 + 3)
    board.session()
    report = [board.word("koza_report", i) for i in range(20)]
    assert report[1:4] == [0, 0, 0] and report[19] == DONE, report
    # Bit 20 (zero-cross update) is set on every gain the engine writes; the
    # stop clears the register to 0.
    assert gains == [0x100000, 0x1ff958, 0], [hex(v) for v in gains]
    board.baseline()
    board.analog.loader_state(0)
    print("PASS headset volume: muted at start, full volume gives the ceiling 0xff958")

    # Spectral suppression (the default; HID report 6 = 2 again at task 300): every capture
    # block after it is worked and written back over its slot, the packets
    # keep flowing, and the work never falls behind.
    board = Board(build("-DKOZA_HEADSET_OUTPUT", spectral=True))
    board.put(board.symbols["sim_noise_at"], 300)
    board.put(board.symbols["sim_noise"], 2)
    rewrites = []
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda *a: rewrites.append(a[2]),
                       begin=engine.RX_SLOTS, end=engine.RX_SLOTS + engine.RX_SLOT_COUNT * engine.RX_WORDS * 4 - 1)
    board.session()
    report = [board.word("koza_report", i) for i in range(20)]
    assert report[1:4] == [0, 0, 0] and report[19] == DONE, report
    rx, ms = report[7], report[4]
    assert board.word("noise_mode") == 2 and board.word("ns_tables") & 0xff == 1
    # The default without a request is the spectral mode too.
    plain = Board(build("-DKOZA_HEADSET_OUTPUT", spectral=True, session=300))
    plain.session()
    assert plain.word("noise_mode") == 2 and plain.word("koza_report", 1) == 0
    blocks = board.word("sim_blocks")
    rewritten = len(rewrites) // engine.RX_WORDS
    assert len(rewrites) % engine.RX_WORDS == 0 and rewritten >= rx - 600 // engine.CAPTURE_MS, (rewritten, rx)
    assert blocks >= engine.CAPTURE_MS * (rx - 200 // engine.CAPTURE_MS), (blocks, rx)
    board.baseline()
    board.analog.loader_state(0)
    print(f"PASS headset spectral suppression (the default): {rewritten} blocks written back "
          f"({rx} RX blocks at the report), {blocks} capture packets in {ms} ms")

    # Host transparency request (HID feature report 3): +18 dB, LED red.
    board = Board(build("-DKOZA_HEADSET_OUTPUT"))
    board.put(board.symbols["sim_level_at"], 500)
    board.put(board.symbols["sim_level"], 3)
    adc = []
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda *a: adc.append(a[4]) if a[2] == engine.ADC else None,
                       begin=engine.ADC, end=engine.ADC + 3)
    leds = []
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda *a: leds.append(a[4] & 0xe) if a[2] == GPIO else None,
                       begin=GPIO, end=GPIO + 3)
    board.session()
    report = [board.word("koza_report", i) for i in range(20)]
    assert report[1:4] == [0, 0, 0] and report[16:19] == [0, 0, 3] and report[19] == DONE, report
    levels = [v for v in adc if v in (0x10ff, 0x107f, 0x1067, 0x104f)]
    assert levels == [0x1067, 0x104f], [hex(v) for v in adc]
    changes = [v for i, v in enumerate(leds) if i == 0 or v != leds[i - 1]]
    assert changes == [4, 8, 0], leds
    board.baseline()
    board.analog.loader_state(0)
    print("PASS headset host transparency request sets +18 dB and the LED")

    # Hum filter: the stages are in the codec's IIR_A memory before IIR_A is
    # enabled, the microphone is routed through them only after that, and both
    # are undone at the end.
    board = Board(build("-DKOZA_HEADSET_OUTPUT", "-DKOZA_HUM_FILTER=1"))
    events = []
    for name, address in (("adc0", engine.ADC0), ("iir", engine.CODEC + 0xe0)):
        board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda *a, n=name: events.append((n, a[4])),
                           begin=address, end=address + 3)
    first_stage = []
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda *a: first_stage.append(len(events)),
                       begin=engine.CODEC + 0x3000, end=engine.CODEC + 0x3000 + 3)
    board.session()
    stages = struct.unpack("<20i", board.cpu.mem_read(engine.CODEC + 0x3000, 80))
    assert stages[:5] == (266447780, -132244662, -266455085, 133227542, 133227542), stages
    assert stages[15:] == (267857809, -133691723, -267857809, 133954725, 133954725), stages
    iir = [i for i, e in enumerate(events) if e[0] == "iir"]
    routed = [i for i, e in enumerate(events) if e[0] == "adc0" and e[1] & 1 << 30]
    assert [events[i][1] for i in iir] == [0x800 | 4 << 15, 0], events
    # first_stage holds how many events came before the first stage write.
    assert first_stage and first_stage[0] <= iir[0] < routed[0], (first_stage, iir, routed)
    assert routed[-1] < iir[-1] and events[-1] == ("iir", 0), events
    board.baseline()
    board.analog.loader_state(0)
    print("PASS headset hum filter: 4 stages loaded, IIR_A on, then the microphone routed; all undone")

    # Standalone build, as the flash switch starts it with boot mode bit 31
    # set: the watchdog is fed throughout, the bit is cleared once the engine
    # has run for 3 s, and the end of the session sets it again and resets
    # the chip so that this power-up continues in the stock firmware.
    board = Board(build("-DKOZA_HEADSET_OUTPUT", "-DKOZA_STANDALONE", session=4000))
    board.cpu.mem_map(0x40002000, 4096)
    board.cpu.mem_map(0x40180000, 4096)  # USB core, read by the entry snapshot
    board.put(0x40000060, 0x000c2162)  # the loader's clocks: the cold start leaves them
    board.put(0x40000050, 0x80000002)
    writes = {"mode": [], "feed": 0, "reset": []}
    def on_mode(cpu, access, address, size, value, data):
        writes["mode"].append((board.ms, value))
    def on_feed(cpu, access, address, size, value, data):
        writes["feed"] += 1
    def on_reset(cpu, access, address, size, value, data):
        writes["reset"].append(value)
        cpu.emu_stop()
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, on_mode, begin=0x40000050, end=0x40000053)
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, on_feed, begin=0x4000200c, end=0x4000200f)
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, on_reset, begin=0x4000003c, end=0x4000003f)
    board.cpu.reg_write(UC_ARM_REG_SP, STACK)
    board.cpu.reg_write(UC_ARM_REG_LR, engine.STOP | 1)
    board.cpu.emu_start(ENTRY | 1, engine.STOP, count=900_000_000)
    assert writes["reset"] == [1 << 15], writes["reset"]
    (healthy_ms, cleared), (_, attempt) = writes["mode"]
    # 3 s from the start of serving, which follows the USB start.
    assert cleared == 0 and 3000 <= healthy_ms < 3600, writes["mode"]
    assert attempt == (1 << 31) >> 2, hex(attempt)  # stored two bits higher: bit 31
    assert writes["feed"] > 1000 and board.word("koza_report", 0) == 0x4b5a4853
    print(f"PASS headset standalone: watchdog fed {writes['feed']} times, healthy at "
          f"{healthy_ms} ms, attempt set again and chip reset at the end")

    # The same start with a host that never configures the device: the attempt
    # bit stays set and the watchdog is no longer fed after 10 s.
    board = Board(build("-DKOZA_HEADSET_OUTPUT", "-DKOZA_STANDALONE", session=14000))
    board.cpu.mem_map(0x40002000, 4096)
    board.cpu.mem_map(0x40180000, 4096)  # USB core, read by the entry snapshot
    board.put(0x40000060, 0x000c2162)  # the loader's clocks: the cold start leaves them
    board.put(0x40000050, 0x80000002)
    board.put(board.symbols["sim_mounted"], 0)
    fed, modes = [], []
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda c, a, ad, s, v, d: fed.append(board.ms),
                       begin=0x4000200c, end=0x4000200f)
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda c, a, ad, s, v, d: modes.append(v),
                       begin=0x40000050, end=0x40000053)
    board.cpu.hook_add(UC_HOOK_MEM_WRITE, lambda c, a, ad, s, v, d: c.emu_stop(),
                       begin=0x4000003c, end=0x4000003f)
    board.cpu.reg_write(UC_ARM_REG_SP, STACK)
    board.cpu.reg_write(UC_ARM_REG_LR, engine.STOP | 1)
    board.cpu.emu_start(ENTRY | 1, engine.STOP, count=2_000_000_000)
    # port_ms starts after the entry probe, a few sim ms after the board clock.
    assert 9990 <= fed[-1] <= 10010 and board.ms > 13000, (fed[-1], board.ms)
    assert modes == [(1 << 31) >> 2], modes  # never cleared
    print(f"PASS headset standalone without a host: watchdog last fed at {fed[-1]} ms, attempt bit kept")

    # Latency and listening builds: every step is applied in order, none faults.
    for flag, count in (("-DKOZA_HEADSET_LATENCY", 7), ("-DKOZA_HEADSET_AB", 9)):
        board = Board(build("-DKOZA_HEADSET_OUTPUT", flag, "-DKOZA_STEP_SCALE=50u", session=1500))
        dac = []
        board.cpu.hook_add(UC_HOOK_MEM_WRITE,
                           lambda *a, dac=dac: dac.append(a[4]) if a[2] == engine.DAC else None,
                           begin=engine.DAC, end=engine.DAC + 3)
        board.session()
        report = [board.word("koza_report", i) for i in range(20)]
        assert report[1:4] == [0, 0, 0] and report[6] == count and report[19] == DONE, report
        on = 0x150200 + 7
        bypass = [v for v in dac if v & 0x3800]
        assert bypass == [on | 0x800, on | 0x800, on | 0x1800, on | 0x1800], [hex(v) for v in dac]
        board.baseline()
        board.analog.loader_state(0)
        print(f"PASS headset {flag[15:].lower()} build applies {count} steps and restores the loader state")

if __name__ == "__main__":
    main()
