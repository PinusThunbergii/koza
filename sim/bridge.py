"""Run the Koza digital TX state machine on a synthetic Cortex-M4 and DMA.

Requires Unicorn 2.1.4 and ARM GCC. The temporary ELF only exposes test entry
points. No startup, USB stack, device access or analog model.
"""
from pathlib import Path
import struct
import subprocess
import tempfile

from unicorn import UC_ARCH_ARM, UC_HOOK_MEM_WRITE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_M4)

ROOT = Path(__file__).resolve().parents[1]
RAM = 0x20000000
CODEC = 0x40300000
DMA = 0x40130000
CLOCK = 0x40000000
TIMER = 0x40004004
STOP = RAM + 0xF000
SAMPLES = RAM + 0x8000
REPORT = RAM + 0x8200
SOURCE, DEST, LINK, CONTROL, CONFIG = (DMA + 4*i for i in range(64, 69))
TC, ERROR, ENABLED = (DMA + 4*i for i in (5, 6, 7))
TX = CODEC + 24
ENGINE = CODEC + 140
OFF = 0x150200


def compile_image(*, audio=False, tone=False):
    with tempfile.TemporaryDirectory() as tmp:
        elf = Path(tmp) / "bridge.elf"
        extra = (["sim/bridge_audio.c", "core/output.c", "core/dac.c",
                  "-Wl,--wrap=pcm_receive,--wrap=pcm_render"] if audio else [])
        if tone:
            assert not audio
            extra = ["-DKOZA_SIM_TONE", "core/tone.c", "core/dac.c", "core/output.c"]
        subprocess.run(["arm-none-eabi-gcc", "-std=c17", "-Os", "-mcpu=cortex-m4", "-mthumb",
                        "-mfloat-abi=soft", "-ffreestanding", "-nostdlib", "-Icore",
                        "-Wl,-Ttext=0x20000000,-e,bridge_poll", "platform/bes3005/usb/bridge.c",
                        "core/pcm.c", *extra, "-lgcc", "-o", elf], cwd=ROOT, check=True)
        return read_image(elf)


def read_image(elf, limit=SAMPLES):
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / "bridge.bin"
        subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", elf, binary], check=True)
        symbols = {}
        for line in subprocess.check_output(["arm-none-eabi-nm", elf], text=True).splitlines():
            fields = line.split()
            if len(fields) == 3:
                symbols[fields[2]] = int(fields[0], 16)
        assert RAM <= symbols["bridge_poll"] < symbols["__bss_end__"] < limit
        return binary.read_bytes(), symbols


class Board:
    ram_size = 0x10000
    stop = STOP
    report_address = REPORT
    samples = SAMPLES

    def __init__(self, image):
        code, self.symbols = image
        self.cpu = Uc(UC_ARCH_ARM, UC_MODE_MCLASS | UC_MODE_THUMB)
        self.cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M4)
        self.cpu.mem_map(RAM, self.ram_size)
        self.cpu.mem_write(RAM, code)
        for base in (DMA, CODEC, CLOCK, TIMER & ~4095):
            self.cpu.mem_map(base, 4096)
        self.initial = {CLOCK+0xa4: 0x202, CLOCK+0xac: 0x0a418820, ENABLED: 0xc0,
                        DMA+48: 0xff1, CODEC+8: 68, TX: 16, CODEC+48: 1,
                        CODEC+72: 63, CODEC+128: 0x87c, ENGINE: OFF}
        for address, value in self.initial.items():
            self.put(address, value)
        self.put(TIMER, 160)  # exercise wrap during the ordinary run
        self.cpu.hook_add(UC_HOOK_MEM_WRITE, self.write, begin=CLOCK, end=CODEC+4095)
        self.started = 0

    def get(self, address):
        return int.from_bytes(self.cpu.mem_read(address, 4), "little")

    def put(self, address, value):
        self.cpu.mem_write(address, struct.pack("<I", value & 0xffffffff))

    def write(self, cpu, access, address, size, value, data):
        assert size == 4
        if address == CONFIG:
            assert value in (0, 0x841)
            self.put(ENABLED, 0xc0 | (value & 1))
        elif address == CODEC and value == 0x21:
            assert self.get(CONFIG) == 0x841
            self.put(TX, 20)
            self.put(CONTROL, self.get(CONTROL)-4)
        elif address == ENGINE:
            assert value in (OFF, OFF+1)
            self.started += value == OFF+1
        elif address == DMA+8:
            self.put(TC, self.get(TC) & ~value)
        elif address == DMA+16:
            self.put(ERROR, self.get(ERROR) & ~value)
        elif address == CODEC+4 and value == 2:
            self.put(TX, 16)

    def call(self, function, arg=0):
        cpu = self.cpu
        cpu.reg_write(UC_ARM_REG_SP, self.stop)
        cpu.reg_write(UC_ARM_REG_LR, self.stop | 1)
        cpu.reg_write(UC_ARM_REG_R0, arg)
        cpu.emu_start(self.symbols["bridge_"+function] | 1, self.stop, count=50000)
        assert cpu.reg_read(UC_ARM_REG_PC) == self.stop

    def report(self):
        self.call("report", self.report_address)
        values = struct.unpack("<11H", self.cpu.mem_read(self.report_address, 22))
        assert values[0] == 0x4b5a
        return values[1:]

    def start(self):
        for _ in range(3):
            self.call("packet", self.samples)
            self.call("poll")
        assert self.report()[:4] == (1, 3, 2, 0)
        assert self.started == 1

    def check_audio(self, number, data):
        assert data == bytes(192)

    def complete(self, number, *, blocks=3000, pending=0):
        # Complete a block, then fetch the actual descriptor written by the ARM code.
        base = self.symbols["slots"] + ((number-1) % 2)*192
        source = self.get(SOURCE)
        assert base <= source < base+192
        assert self.get(DEST) == CODEC+28
        self.check_audio(number, bytes(self.cpu.mem_read(base, 192)))
        link = self.get(LINK)
        self.put(TIMER, self.get(TIMER)-16)
        self.put(TC, 1)
        self.put(TX, 16 + pending)
        if number == blocks:
            assert link == 0
            self.put(ENABLED, 0xc0)
            self.put(CONFIG, 0x840)
            self.put(SOURCE, base+190)
            self.put(CONTROL, 0)
        else:
            assert link == self.symbols["nodes"] + (number-1) % 4 * 16
            self.cpu.mem_write(SOURCE, bytes(self.cpu.mem_read(link, 16)))
            assert self.get(CONTROL) == 0x84240060

    def stopped(self, expected):
        report = self.report()
        assert report[0] == expected, report
        for address, value in self.initial.items():
            assert self.get(address) == value, hex(address)
        for address in (SOURCE, DEST, LINK, CONTROL, CONFIG, TC, ERROR, CODEC,
                        CODEC+4, CODEC+228, CODEC+232):
            assert self.get(address) == 0, hex(address)
        self.call("cancel")
        if "bridge_packet" in self.symbols:
            self.call("packet", self.samples)
        else:
            self.call("tone", 1)
        self.call("poll")
        assert self.report() == report
        return report


def run(image, board_type=Board):
    board = board_type(image)
    board.start()
    for number in range(1, 3001):
        board.complete(number)
        if number <= 2997:
            board.call("packet", SAMPLES)
        board.call("poll")
    board.call("poll")
    result = board.stopped(2)
    assert result == (2, 3000, 3000, 3000, 48000, 0, 0, 0, 0, 374)
    print("PASS nominal", result)
    return board


def faults(image):
    outcomes = {"cancel": 20, "nonzero": 3, "short": 17, "dma": 11, "timeout": 11,
                "link": 12, "underrun": 14, "source": 15, "clock": 16, "late": 18}
    for case, expected in outcomes.items():
        board = Board(image)
        board.start()
        # Reach the first adjustment with the next eight-packet update pending.
        for block in range(1, 8):
            board.complete(block)
            board.call("packet", SAMPLES)
            board.call("poll")
        assert board.report()[:4] == (1, 10, 9, 7)
        if case == "cancel":
            board.call("cancel")
        elif case == "nonzero":
            board.cpu.mem_write(SAMPLES+190, b"\x01\x00")
            board.call("packet", SAMPLES)
        elif case == "short":
            board.call("packet", 0)
        elif case == "dma":
            board.put(ERROR, 1)
        elif case == "timeout":
            board.put(TIMER, board.get(TIMER)-28)
            board.call("poll")
            assert board.report()[0] == 1
            board.put(TIMER, board.get(TIMER)-1)
        elif case == "link":
            board.complete(8)
            board.put(LINK, 0)
        elif case == "source":
            board.complete(8)
            board.put(SOURCE, board.get(SOURCE)+192)
        elif case == "clock":
            board.call("packet", SAMPLES)
        elif case == "late":
            board.complete(8)
            board.call("poll")
            board.put(CONTROL, 0)
            board.call("packet", SAMPLES)
            board.call("poll")
            assert board.report()[0] == 1
            board.call("packet", SAMPLES)
        elif case == "underrun":
            for block in (8, 9, 10):
                board.complete(block)
                board.call("poll")
        board.call("poll")
        print("PASS", case, board.stopped(expected))


def rate_limits(image):
    # Inject positions on either side of update 1, measured in FIFO halfwords.
    for error in (-81, -80, -1, 0, 1, 80, 81):
        board = Board(image)
        board.start()
        for block in range(1, 8):
            board.complete(block)
            board.call("packet", SAMPLES)
            board.call("poll")
        if error >= 0:
            board.complete(8)
        progressed = error % 96
        board.put(CONTROL, 0x84240060 - progressed)
        board.put(SOURCE, board.get(SOURCE) + 2*progressed)
        board.call("packet", SAMPLES)
        board.call("poll")
        report = board.report()
        assert report[8] == abs(error)
        if abs(error) > 80:
            board.stopped(16)
            continue
        expected = min(0x44000000, max(0x3e000000, 1100585370 - error*1398101))
        assert report[0] == 1 and report[9] == 1
        assert board.get(CODEC+232) == expected and board.get(CODEC+228) == 15
        board.call("cancel")
        board.stopped(20)
    print("PASS rate limits and sign")


def early_stops(image):
    for packet_count in (1, 2, 3):
        board = Board(image)
        for _ in range(packet_count):
            board.call("packet", SAMPLES)
            board.call("poll")
        board.call("cancel")
        board.stopped(20)
        assert board.started == int(packet_count == 3)
    board = Board(image)
    board.put(CLOCK+0xa4, 0)
    for _ in range(3):
        board.call("packet", SAMPLES)
    board.call("poll")
    assert board.report()[0] == 5 and not board.started
    assert board.get(CLOCK+0xa4) == 0
    print("PASS priming cancellation, FIFO clear and baseline rejection")


if __name__ == "__main__":
    if not __debug__:
        raise SystemExit("Run without -O to enable assertions")
    image = compile_image()
    run(image)
    faults(image)
    rate_limits(image)
    early_stops(image)
