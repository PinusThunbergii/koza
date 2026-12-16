"""Force one tick between the foreground check and the attempt to sleep."""
from pathlib import Path
import re
import subprocess
import sys

renode, elf = sys.argv[1:]
model = Path(__file__).resolve().parents[1] / "sim/core.repl"
script = Path("wait.resc").resolve()
script.write_text(f"""mach create
logLevel 3
machine LoadPlatformDescription @{model}
sysbus LoadELF @{elf}
sysbus.cpu VectorTableOffset 0x20004000
emulation RunFor "0.008"
sysbus ReadDoubleWord 0x20008000
sysbus ReadDoubleWord 0x20008004
sysbus ReadDoubleWord 0x20008008
quit
""")
run = subprocess.run([renode, "--disable-gui", "--console", "--plain", str(script)],
                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                     text=True, timeout=30, check=True)
print(run.stdout)
values = [int(x, 16) for x in re.findall(r"(?im)^[ \t]*0x([\da-f]{8})", run.stdout)]
if values != [1, 1, 2]:
    sys.exit(f"Unexpected foreground wake times: {values}")
