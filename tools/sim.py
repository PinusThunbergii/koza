"""Run the virtual ARM image. Only the firmware can publish the pass marker."""
from pathlib import Path
import re
import subprocess
import sys

renode, elf = sys.argv[1:]
model = Path(__file__).resolve().parents[1] / "sim/core.repl"
script = Path("run.resc").resolve()
script.write_text(f"""mach create
machine LoadPlatformDescription @{model}
sysbus LoadELF @{elf}
sysbus.cpu VectorTableOffset 0x20004000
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
quit
""")
result = subprocess.run(
    [renode, "--disable-gui", "--console", "--plain", str(script)],
    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=35, text=True,
    stdin=subprocess.DEVNULL,
)
print(result.stdout)
words = re.findall(r"(?im)^\s*0x([\da-f]+)\s*$", result.stdout)
values = [int(word, 16) for word in words]
if result.returncode or len(values) != 12:
    sys.exit("Missing Renode observations")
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
