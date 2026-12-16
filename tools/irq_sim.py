"""Verify interrupt delivery, caller restoration and masked-entry refusal."""
from pathlib import Path
import re
import subprocess
import sys

renode, elf = sys.argv[1:]
model = Path(__file__).resolve().parents[1] / "sim/irq.repl"
script = Path("irq.resc").resolve()
script.write_text(f"""mach create
logLevel 3
machine LoadPlatformDescription @{model}
sysbus LoadELF @{elf}
sysbus.cpu VectorTableOffset 0x20004000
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
quit
""")
run = subprocess.run([renode, "--disable-gui", "--console", "--plain", str(script)],
                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                     text=True, timeout=30, check=True)
print(run.stdout)
values = [int(x, 16) for x in re.findall(r"(?im)^[ \t]*0x([\da-f]{8})", run.stdout)]
if values != [0, 0x20006400, 0x4B5A0140, 0x2000C000, 0x20004000, 1, 1, 4, 0, 0]:
    sys.exit(f"Unexpected IRQ window result: {values}")
