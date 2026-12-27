"""Run the continuous codec duplex engine on a synthetic Cortex-M4 and DMA.

The model follows docs/codec-interface.md sections 3 and 4: RX on DMA
channel 0 with CAPTURE_MS-long nodes, TX on channel 1 with 1 ms nodes, linked
lists that end in a terminal node, and the codec status words the start
sequence checks. Model time advances with TIMER0 reads, so the engine's own
waits move the DMA. The USB clock runs 0.2 percent fast to exercise rate
tracking. No T1 is involved.
"""
from pathlib import Path
import re
import struct
import subprocess
import tempfile

from unicorn import (UC_ARCH_ARM, UC_HOOK_MEM_READ, UC_HOOK_MEM_WRITE, UC_MODE_MCLASS,
                     UC_MODE_THUMB, Uc)
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1,
                               UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_M4)

ROOT = Path(__file__).resolve().parents[1]
RAM = 0x20000000
STOP = RAM + 0x27000
BUFFER = RAM + 0x20000
STATS = RAM + 0x26000
CODEC = 0x40300000
DMA = 0x40130000
CLOCK = 0x40000000
TIMER = 0x40004004
RX_SLOTS = 0x20018000
_capture = (Path(__file__).resolve().parent.parent / "platform/bes3005/usb/capture_pcm.h").read_text()
CAPTURE_MS = int(re.search(r"CAPTURE_MS = (\d+),", _capture).group(1))
RX_WORDS = 48 * CAPTURE_MS
RX_SLOT_COUNT = 160 // CAPTURE_MS
FIFO = CODEC + 0x1c
OFF = 0x150200
TC, ERROR, ENABLED = (DMA + 4*i for i in (5, 6, 7))
CH = (DMA + 0x100, DMA + 0x120)


def reg(word):
    return CODEC + 4*word


CONFIG, FLUSH, TX_STATUS, MODE, RESET, ADC, ADC0, DAC = (reg(w) for w in (0, 1, 6, 12, 18, 32, 33, 35))
RSPL, TX_STEP, RX_STEP = reg(57), reg(58), reg(59)


def build():
    with tempfile.TemporaryDirectory() as tmp:
        elf = Path(tmp) / "engine.elf"
        subprocess.run(["arm-none-eabi-gcc", "-std=c17", "-Os", "-mcpu=cortex-m4", "-mthumb",
                        "-mfloat-abi=soft", "-ffreestanding", "-nostdlib", "-Wall", "-Wextra",
                        "-Werror", "-Iplatform/bes3005", "-Wl,-Ttext=0x20000000,-e,sim_start",
                        "sim/engine_entry.c", "platform/bes3005/engine.c", "core/tx_drift.c", "-lgcc", "-o", elf],
                       cwd=ROOT, check=True)
        binary = Path(tmp) / "engine.bin"
        subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", elf, binary], check=True)
        symbols = {}
        for line in subprocess.check_output(["arm-none-eabi-nm", elf], text=True).splitlines():
            fields = line.split()
            if len(fields) == 3:
                symbols[fields[2]] = int(fields[0], 16)
        assert symbols["__bss_end__"] < RX_SLOTS
        return binary.read_bytes(), symbols


class Board:
    def __init__(self, image):
        code, self.symbols = image
        cpu = self.cpu = Uc(UC_ARCH_ARM, UC_MODE_MCLASS | UC_MODE_THUMB)
        cpu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_M4)
        cpu.mem_map(RAM, 0x28000)
        cpu.mem_write(RAM, code)
        # The codec block reaches the IIR stage memory at +0x3000.
        cpu.mem_map(CODEC, 0x4000)
        for base in (DMA, CLOCK):
            cpu.mem_map(base, 4096)
        cpu.mem_map(TIMER & ~4095, 4096)
        baseline = {reg(2): 0x44, TX_STATUS: 0x10, MODE: 1, RESET: 63, ADC: 0x87c, ADC0: 8,
                    DAC: OFF, ENABLED: 0xc0, DMA + 48: 0xff1, CLOCK + 0xa4: 0x202,
                    CLOCK + 0xac: 0x0a418820, TIMER: 1000}
        for address, value in baseline.items():
            self.put(address, value)
        self.ticks = 0
        self.ms = 0
        self.tx_owed = 0.0
        self.tx = []        # halfwords delivered to the codec FIFO
        self.rx_word = 0    # next word the ADC produces
        self.halt = False
        self.loud = False
        cpu.hook_add(UC_HOOK_MEM_WRITE, self.on_write, begin=CODEC, end=CODEC + 4095)
        cpu.hook_add(UC_HOOK_MEM_WRITE, self.on_dma, begin=DMA, end=DMA + 4095)
        cpu.hook_add(UC_HOOK_MEM_READ, self.on_timer, begin=TIMER, end=TIMER + 3)

    def get(self, address):
        return int.from_bytes(self.cpu.mem_read(address, 4), "little")

    def put(self, address, value):
        self.cpu.mem_write(address, struct.pack("<I", value & 0xffffffff))

    # Codec side effects seen on T1 (docs/codec-interface.md sections 3 and 4).
    def on_write(self, cpu, access, address, size, value, data):
        if address == CONFIG:
            if value == 5:
                self.put(TX_STATUS, 0x20)
            elif value == 0x37:
                assert self.get(ENABLED) == 0xc3
                self.consume(1, 4)
                self.put(TX_STATUS, 0x24)
        elif address == FLUSH and value == 2:
            self.put(TX_STATUS, 0x20)

    def on_dma(self, cpu, access, address, size, value, data):
        if address in (CH[0] + 16, CH[1] + 16):
            n = CH.index(address - 16)
            assert value in (0, (0x1001, 0x841)[n]), hex(value)
            enabled = self.get(ENABLED)
            self.put(ENABLED, enabled | (1 << n) if value else enabled & ~(1 << n))
        elif address == DMA + 8:
            self.put(TC, self.get(TC) & ~value)
        elif address == DMA + 16:
            self.put(ERROR, self.get(ERROR) & ~value)

    def on_timer(self, cpu, access, address, size, value, data):
        self.advance(1)

    def advance(self, ticks):
        self.put(TIMER, self.get(TIMER) - ticks)
        running = self.get(CONFIG) == 0x3f and not self.halt
        if running:
            # TX moves continuously, so a step change shows in the timing of
            # block ends at once. The TX resampler step scales consumption;
            # nominal is 48 frames (96 words) per ms, 6 words per tick.
            step = self.get(TX_STEP) or 0x4189374c
            self.tx_owed += 6 * ticks * step / 0x4189374c
            units = int(self.tx_owed) & ~1
            self.tx_owed -= units
            self.consume(1, units)
        self.ticks += ticks
        while self.ticks >= 16:
            self.ticks -= 16
            self.ms += 1
            if running:
                self.consume(0, 48)   # 48 mono words per ms

    def consume(self, n, units):
        base = CH[n]
        if not self.get(ENABLED) & (1 << n):
            return
        while units:
            control = self.get(base + 12)
            count = control & 0xfff
            take = min(units, count)
            if n:
                src = self.get(base)
                assert self.get(base + 4) == FIFO and control & (1 << 26)
                # 24-bit samples in 32-bit words; back to the 16-bit ramp.
                self.tx += [v >> 8 for v in struct.unpack(f"<{take}i", self.cpu.mem_read(src, 4*take))]
                self.put(base, src + 4*take)
            else:
                dst = self.get(base + 4)
                assert self.get(base) == FIFO and control & (1 << 27)
                # Below half scale (the engine's howl threshold) unless loud.
                words = ([0x7ffff] * take if self.loud else
                         [(self.rx_word + i) & 0x3ffff for i in range(take)])
                self.cpu.mem_write(dst, struct.pack(f"<{take}I", *words))
                self.rx_word += take
                self.put(base + 4, dst + 4*take)
            units -= take
            count -= take
            self.put(base + 12, (control & ~0xfff) | count)
            if count:
                continue
            link = self.get(base + 8)
            if not link:
                self.put(ENABLED, self.get(ENABLED) & ~(1 << n))
                self.put(TC, self.get(TC) | (1 << n))
                return
            node = struct.unpack("<4I", self.cpu.mem_read(link, 16))
            for i, value in enumerate(node):
                self.put(base + 4*i, value)

    def call(self, name, *args):
        cpu = self.cpu
        cpu.reg_write(UC_ARM_REG_SP, STOP)
        cpu.reg_write(UC_ARM_REG_LR, STOP | 1)
        for r, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1), args):
            cpu.reg_write(r, value)
        cpu.emu_start(self.symbols["sim_" + name] | 1, STOP, count=20_000_000)
        assert cpu.reg_read(UC_ARM_REG_PC) == STOP
        return cpu.reg_read(UC_ARM_REG_R0)

    def stats(self):
        self.call("stats", STATS)
        keys = ("rx_blocks", "tx_blocks", "underruns", "dropped", "rate_updates", "fifo", "step",
                "howl")
        return dict(zip(keys, struct.unpack("<8I", self.cpu.mem_read(STATS, 32))))

    def play(self, frames):
        data = b"".join(struct.pack("<ii", left << 8, right << 8) for left, right in frames)
        self.cpu.mem_write(BUFFER, data)
        self.call("play", BUFFER, len(frames))

    def baseline(self):
        assert self.get(CONFIG) == 0 and self.get(MODE) == 1 and self.get(ADC) == 0x87c
        assert self.get(ADC0) == 8 and self.get(DAC) == OFF and self.get(RSPL) == 0
        assert self.get(CODEC + 0xe0) == 0  # IIR off
        assert self.get(TX_STEP) == 0 and self.get(RX_STEP) == 0
        assert self.get(ENABLED) == 0xc0 and not self.get(TC) and not self.get(ERROR)
        for base in CH:
            assert not any(self.get(base + 4*i) for i in range(5))


def ramp(start, count):
    return [((start + i) & 0x7fff, -((start + i) & 0x7fff)) for i in range(count)]


def duplex(image, ratio, seconds, pause=None):
    """USB delivers `ratio` times the nominal rate, by model time. `pause`
    is (start ms, length ms) during which the host sends nothing."""
    board = Board(image)
    assert board.call("start", 0) == 0
    played = 0
    owed = 0.0
    fed = board.ms
    stop_feed = seconds * 1000 - 400
    depth = []
    while board.ms < seconds * 1000:
        board.advance(16)
        while fed < board.ms:
            fed += 1
            if 200 <= fed < stop_feed and not (pause and pause[0] <= fed < sum(pause)):
                owed += 48 * ratio
        n = int(owed)
        owed -= n
        if n:
            board.play(ramp(played, n))
            played += n
        assert board.call("poll") == 0, board.ms
        # Depth samples, leaving out 2 s after a pause while the queue refills.
        if board.ms % 50 == 0 and board.ms < stop_feed:
            if pause and pause[0] <= board.ms < pause[0] + 2000:
                depth.append(None)
            else:
                depth.append(board.stats()["fifo"])
    stats = board.stats()
    assert board.call("stop") == 0
    board.baseline()
    left = board.tx[0::2]
    right = board.tx[1::2]
    assert all(-l == r for l, r in zip(left, right))
    first = next(i for i, v in enumerate(left) if v)
    audio = left[first - 1:]
    # Contiguous ramp: each frame follows the previous one unless TX underran.
    gaps = sum(1 for a, b in zip(audio, audio[1:]) if b and b != (a + 1) & 0x7fff)
    assert stats["rx_blocks"] >= seconds * (1000 // CAPTURE_MS) - 10 * 40 // CAPTURE_MS and stats["tx_blocks"] >= seconds * 1000 - 200
    assert stats["rate_updates"] > 0 and stats["dropped"] == 0, stats
    # The host stops sending 400 ms before the end without closing the
    # stream: the empty queue then is not an underrun. A pause mid-stream is.
    assert stats["underruns"] == (1 if pause else 0) and gaps <= stats["underruns"], (gaps, stats)
    # After the first 4 s the mean depth stays near the 192-frame target.
    settled = [d for d in depth[80:] if d is not None]
    assert settled and max(abs(d - 192) for d in settled) <= 64, (min(settled), max(settled))
    # RX words arrive in order in the last completed slots.
    last = board.rx_word // RX_WORDS  # the drain after stop keeps RX running
    assert board.rx_word % RX_WORDS == 0 and last >= stats["rx_blocks"]
    for block in range(last - 4, last):
        words = struct.unpack(f"<{RX_WORDS}I", board.cpu.mem_read(RX_SLOTS + (block % RX_SLOT_COUNT) * RX_WORDS * 4, RX_WORDS * 4))
        assert all(((block * RX_WORDS + i) & 0x3ffff) == w for i, w in enumerate(words)), block
    ppm = round((ratio - 1) * 1e6)
    print(f"PASS engine {seconds} s duplex at {ppm:+d} ppm USB clock: depth "
          f"{min(settled)}..{max(settled)} after 4 s, step {stats['step']:#x}, gaps {gaps}")


def main():
    image = build()
    for ratio in (1.015, 0.985, 1.0002):
        duplex(image, ratio, 10)
    duplex(image, 1.0, 8, pause=(5000, 30))

    board = Board(image)
    board.halt = True  # DMA stops moving: the chain must not run past its end
    assert board.call("start", 0) == 0
    status = 0
    for ms in range(40):
        board.advance(16)
        status = board.call("poll")
        if status:
            break
    assert status == 67, status
    assert board.call("stop") == 67  # the first fault is kept
    board.baseline()
    print("PASS engine reports a stalled DMA within", ms, "ms")

    # A full-scale howl with the sidetone on mutes the sidetone and playback
    # goes on.
    board = Board(image)
    assert board.call("start", 0x1067) == 0
    board.loud = True  # samples reach full scale: a feedback howl
    while board.ms < 300 and board.call("adc_cfg") == 0x1067:
        board.advance(16)
        assert board.call("poll") == 0
    muted = board.ms
    assert board.call("adc_cfg") == 0x10ff and muted <= 150, (hex(board.call("adc_cfg")), muted)
    board.loud = False
    for _ in range(30):
        board.advance(16)
        assert board.call("poll") == 0
    assert board.stats()["howl"] >> 16 == 1, board.stats()
    assert board.call("stop") == 0
    board.baseline()
    print(f"PASS engine mutes the sidetone on a full-scale howl at {muted} ms and plays on")

    # With the sidetone off, loud capture (a shout, music leaking into the
    # microphone) never stops the engine.
    board = Board(image)
    assert board.call("start", 0) == 0
    board.loud = True
    while board.ms < 3000:
        board.advance(16)
        assert board.call("poll") == 0, board.ms
    assert board.call("stop") == 0
    board.baseline()
    print("PASS engine plays on through 3 s of full-scale capture without sidetone")


if __name__ == "__main__":
    main()
