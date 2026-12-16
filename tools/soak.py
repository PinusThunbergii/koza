"""Replay deterministic GPIO workloads against the virtual firmware, one boot per seed."""
import argparse
from pathlib import Path
import random
import re
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def workload(seed, elf):
    rng = random.Random(seed)
    commands = ["mach create", "logLevel 3", f"machine LoadPlatformDescription @{ROOT}/sim/core.repl",
                f"sysbus LoadELF @{elf}",
                "sysbus.cpu VectorTableOffset 0x20004000"]
    elapsed = 0
    accepted = []
    expected = []

    def run(ms):
        nonlocal elapsed
        commands.append(f'emulation RunFor "{ms / 1000:.3f}"')
        elapsed += ms

    def check(address, value, tolerance=0):
        commands.append(f"sysbus ReadDoubleWord 0x{address:X}")
        expected.append((elapsed, address, value, tolerance))

    run(10)
    for i in range(32):
        # Keep edges clear of the 20 ms sampling boundary.
        if rng.randrange(2):
            commands.append("sysbus.gpio.button Press")
            run(rng.randint(1, 17))
            commands.append("sysbus.gpio.button Release")
            run(rng.randint(2, 22))
        commands.append("sysbus.gpio.button Press")
        accepted.append(elapsed + 21)
        run(rng.randint(500, 2000) if i % 8 == 0 else rng.randint(24, 160))
        if rng.randrange(2):
            commands.append("sysbus.gpio.button Release")
            run(rng.randint(1, 17))
            commands.append("sysbus.gpio.button Press")
            run(rng.randint(24, 75))
        commands.append("sysbus.gpio.button Release")
        run(rng.randint(24, 60))
        check(0x40001000, 0x10 | (2 << (i % 3)))
        check(0x20008008, i + 1)
        check(0x2000800C, 0)
        if i % 8 == 7:
            check(0x20008000, 0x4B4F5A41)
            check(0x20008004, elapsed, 2)
            for slot, stamp in enumerate(accepted[-8:]):
                check(0x20008010 + 8 * slot, stamp, 2)
                check(0x20008014 + 8 * slot, 1 << ((i - 7 + slot) % 3))
    return "\n".join(commands + ["quit", ""]), expected


def exercise(seed, renode, elf):
    script, expected = workload(seed, elf)
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / "case.resc"
        path.write_text(script)
        run = subprocess.run([renode, "--disable-gui", "--console", "--plain", str(path)],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                             stdin=subprocess.DEVNULL, text=True, timeout=90, check=True)
    words = re.findall(r"(?im)^[ \t]*0x([\da-f]{8})", run.stdout)
    if len(words) != len(expected):
        raise RuntimeError(f"seed={seed} words={len(words)} {run.stdout[:800]}")
    for word, (ms, address, target, tolerance) in zip(words, expected):
        if abs(int(word, 16) - target) > tolerance:
            raise RuntimeError(f"{seed=} {ms=} {address=:#x} expected={target:#x} got={word}")
    print(f"PASS seed={seed} ms={expected[-1][0]} checks={len(words)}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--seconds", type=int, default=0, help="Start new cases within this budget")
    parser.add_argument("--elf", type=Path, default=ROOT / "build/arm/koza.elf")
    parser.add_argument("--renode", default=str(ROOT / "build/tools/renode/renode"))
    args = parser.parse_args()
    deadline = time.monotonic() + args.seconds
    seed = args.seed
    while True:
        exercise(seed, args.renode, args.elf.resolve())
        seed += 1
        if time.monotonic() >= deadline:
            break
