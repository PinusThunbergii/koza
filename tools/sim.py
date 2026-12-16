"""Run the virtual ARM image. Only the firmware can publish the pass marker."""
from pathlib import Path
import sys

from renode_case import run_case

renode, elf = sys.argv[1:]
values = run_case(renode, elf, """
emulation RunFor "0.01"
sysbus.gpio.button Press
emulation RunFor "0.01"
sysbus.gpio.button Release
emulation RunFor "0.03"
sysbus ReadDoubleWord 0x40001004
sysbus ReadDoubleWord 0x40001050
sysbus ReadDoubleWord 0x20008008
sysbus.gpio.button Press
emulation RunFor "0.04"
sysbus ReadDoubleWord 0x40001000
sysbus.gpio.button Release
emulation RunFor "0.03"
sysbus.gpio.button Press
emulation RunFor "0.04"
sysbus ReadDoubleWord 0x40001000
sysbus.gpio.button Release
emulation RunFor "0.03"
sysbus.gpio.button Press
emulation RunFor "0.04"
sysbus ReadDoubleWord 0x40001000
sysbus ReadDoubleWord 0x20008000
sysbus ReadDoubleWord 0x20008004
sysbus ReadDoubleWord 0x20008008
sysbus ReadDoubleWord 0x2000800C
sysbus ReadDoubleWord 0x20008010
sysbus ReadDoubleWord 0x20008014
""", model="core", script=Path("run.resc").resolve())
if len(values) != 12:
    sys.exit(f"Expected 12 observations, got {values}")
direction, released, bounce, *rest = values
ports = rest[:3]
marker, ticks, count, missed, first, color = rest[3:]
if direction != 0x0E or not (released & 0x10) or any(port & 0x10 for port in ports):
    sys.exit(f"Unexpected GPIO direction or key level: {values}")
blue, green, red = (port & 0x0E for port in ports)
if (bounce, blue, green, red, marker, count, missed, color) != (0, 2, 4, 8, 0x4B4F5A41, 3, 0, 1):
    sys.exit(f"Unexpected GPIO or checkpoint: {values}")
if not (228 <= ticks <= 231 and 69 <= first <= 72):
    sys.exit(f"SysTick or debounce timing outside tolerance: {values}")
