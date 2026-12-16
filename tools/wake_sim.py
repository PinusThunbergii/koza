"""Distinguish an early EQ edge from a periodic SysTick wake."""
from pathlib import Path
import sys
from renode_case import run_case

renode, elf, mode = sys.argv[1:]
commands = """
sysbus WriteDoubleWord 0x4000D004 0xFFFFFF
sysbus WriteDoubleWord 0x4000D02C 0xC0
emulation RunFor "0.250"
sysbus ReadDoubleWord 0x20008000
sysbus ReadDoubleWord 0xE000E100
"""
if mode == "edge":
    commands += 'sysbus.gpio.button Press\nemulation RunFor "0.020"\n'
else:
    commands += 'emulation RunFor "11.800"\n'
for address in (0x20008000, 0x20008004, 0x20008008, 0xE000E100, 0xE000E200,
                0x40001030, 0x4000D004, 0x4000D02C, 0x200063F0, 0x200063F4, 0x200063F8, 0x200063FC):
    commands += f"sysbus ReadDoubleWord 0x{address:X}\n"
values = run_case(renode, elf, commands, model="eq", script=Path(f"wake-{mode}.resc").resolve(), timeout=65)
result = 0xB0000001 if mode == "edge" else 0xB0000000
if values[:-4] != [0, 512, result, 0x2000C000, 0x20004000, 0, 0, 0, 0xFFFFFF, 0xC0]:
    sys.exit(f"Unexpected wake result: {list(map(hex, values))}")
before, after, ms, events = values[-4:]
if mode == "edge":
    if (ms, events) != (200, 1) or not 3900000 < before - after < 4100000:
        sys.exit(f"Unexpected wake timing: {values}")
elif (ms, events) != (12000, 0):
    sys.exit(f"Unexpected timeout: {values}")
