"""Measure simulated SysTick error and check for missed or repeated events."""
import argparse
from pathlib import Path
import tempfile

from renode_case import ROOT, run_case


def measure(renode, elf, seconds, hold):
    commands = ['emulation RunFor "0.050"', "sysbus ReadDoubleWord 0xE000E014"]
    if hold:
        commands.append("sysbus.gpio.button Press")
    checkpoints = list(range(60, seconds, 60)) + [seconds]
    last = 0
    for point in checkpoints:
        commands.extend([f'emulation RunFor "{point - last}.000"',
                         "sysbus ReadDoubleWord 0x20008004",
                         "sysbus ReadDoubleWord 0x20008008",
                         "sysbus ReadDoubleWord 0x2000800C"])
        last = point
    if hold:
        commands.extend(["sysbus.gpio.button Release", 'emulation RunFor "0.050"',
                         "sysbus.gpio.button Press", 'emulation RunFor "0.050"',
                         "sysbus ReadDoubleWord 0x20008008",
                         "sysbus ReadDoubleWord 0x2000800C",
                         "sysbus ReadDoubleWord 0x40001000"])
    with tempfile.TemporaryDirectory() as folder:
        words = run_case(renode, elf, "\n".join(commands), script=Path(folder) / "clock.resc",
                         timeout=seconds * 2 + 35, verbose=False)
    if len(words) != 1 + len(checkpoints) * 3 + (3 if hold else 0):
        raise RuntimeError(f"Missing clock observations: {words}")
    print(f"reload={words[0]} hold={hold}")
    errors = []
    for i, point in enumerate(checkpoints):
        ticks, presses, missed = words[1 + i * 3:4 + i * 3]
        if presses != int(hold) or missed:
            raise RuntimeError(f"{point=} {presses=} {missed=}")
        error = ticks - (point * 1000 + 50)
        errors.append(error)
        print(f"{point}s error={error:+d} ms presses={presses} missed={missed}")
    if hold and words[-3:] != [2, 0, 4]:
        raise RuntimeError(f"Unexpected re-press result: {words[-3:]}")
    return errors


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--seconds", type=int, default=300)
    parser.add_argument("--hold", action="store_true")
    parser.add_argument("--renode", default=str(ROOT / "build/tools/renode/renode"))
    parser.add_argument("--elf", type=Path, default=ROOT / "build/arm/koza.elf")
    args = parser.parse_args()
    if not 1 <= args.seconds <= 3600:
        parser.error("duration must be 1..3600 seconds")
    errors = measure(args.renode, args.elf.resolve(), args.seconds, args.hold)
    if max(map(abs, errors)) > 2:
        raise SystemExit("Simulated time outside the 2 ms diagnostic tolerance")
