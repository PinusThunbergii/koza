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
emulation RunFor "0.05"
sysbus ReadDoubleWord 0x20008000
quit
""")
result = subprocess.run(
    [renode, "--disable-gui", "--console", "--plain", str(script)],
    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=35, text=True,
    stdin=subprocess.DEVNULL,
)
print(result.stdout)
words = re.findall(r"(?im)^\s*0x([\da-f]+)\s*$", result.stdout)
if result.returncode or [int(word, 16) for word in words] != [0x4B4F5A41]:
    sys.exit("ARM checkpoint missing or unexpected")
