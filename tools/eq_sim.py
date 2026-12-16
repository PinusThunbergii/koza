"""Check edge delivery, bounce, hold, release, re-press and restoration."""
from pathlib import Path
import sys
from renode_case import run_case

renode, elf = sys.argv[1:]
self_test = Path(elf).name == "eq_self_sim.elf"
commands = """
sysbus WriteDoubleWord 0x4000D004 0xFFFFFF
sysbus WriteDoubleWord 0x4000D02C 0xC0
emulation RunFor "0.050"
sysbus ReadDoubleWord 0x40001030
sysbus ReadDoubleWord 0xE000E100
"""
# The simulated pad registers are passive. Supply the edges independently.
pulses = [(200, 100), (200, 100), (250, 200)] if self_test else [(5, 30), (700, 50), (60, 11200)]
for down, up in pulses:
    commands += f"""sysbus.gpio.button Press
emulation RunFor "{down/1000:.3f}"
sysbus.gpio.button Release
emulation RunFor "{up/1000:.3f}"
"""
commands += """sysbus ReadDoubleWord 0x20008000
sysbus ReadDoubleWord 0x20008004
sysbus ReadDoubleWord 0x20008008
sysbus ReadDoubleWord 0x40001030
sysbus ReadDoubleWord 0x40001038
sysbus ReadDoubleWord 0x40001040
sysbus ReadDoubleWord 0x4000D004
sysbus ReadDoubleWord 0x4000D02C
sysbus ReadDoubleWord 0xE000E100
sysbus ReadDoubleWord 0xE000E200
"""
values = run_case(renode, elf, commands, model="eq",
                  script=Path(elf).with_suffix(".resc").resolve(), timeout=65)
result = 0xA0003003 if self_test else 0xA0003002
if values != [16, 512, result, 0x2000C000, 0x20004000, 0, 0, 0, 0xFFFFFF, 0xC0, 0, 0]:
    sys.exit(f"Unexpected EQ window: {list(map(hex, values))}")
