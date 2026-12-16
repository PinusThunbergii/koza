"""Verify interrupt delivery, caller restoration and masked-entry refusal."""
from pathlib import Path
import sys

from renode_case import run_case

renode, elf = sys.argv[1:]
values = run_case(renode, elf, """
emulation RunFor "0.310"
sysbus ReadDoubleWord 0x20008000
sysbus ReadDoubleWord 0xE000ED08
emulation RunFor "0.020"
sysbus ReadDoubleWord 0x20008000
sysbus ReadDoubleWord 0x20008004
sysbus ReadDoubleWord 0x20008008
sysbus ReadDoubleWord 0x2000800C
sysbus ReadDoubleWord 0x20008010
sysbus ReadDoubleWord 0x20008014
sysbus ReadDoubleWord 0x20008018
sysbus ReadDoubleWord 0x2000801C
""", model="irq", script=Path("irq.resc").resolve())
if values != [0, 0x20006400, 0x4B5A0140, 0x2000C000, 0x20004000, 1, 1, 4, 0, 0]:
    sys.exit(f"Unexpected IRQ window result: {values}")
