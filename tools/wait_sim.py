"""Force one tick between the foreground check and the attempt to sleep."""
from pathlib import Path
import sys

from renode_case import run_case

renode, elf = sys.argv[1:]
values = run_case(renode, elf, """
emulation RunFor "0.008"
sysbus ReadDoubleWord 0x20008000
sysbus ReadDoubleWord 0x20008004
sysbus ReadDoubleWord 0x20008008
""", model="core", script=Path("wait.resc").resolve())
if values != [1, 1, 2]:
    sys.exit(f"Unexpected foreground wake times: {values}")
