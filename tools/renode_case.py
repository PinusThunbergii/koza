"""Run one Cortex-M4 monitor script and collect explicit 32-bit reads."""
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def run_case(renode, elf, commands, *, model="core", script, timeout=35, verbose=True):
    platform = ROOT / "sim" / f"{model}.repl"
    script.write_text(f"""mach create
logLevel 3
machine LoadPlatformDescription @{platform}
sysbus LoadELF @{elf}
sysbus.cpu VectorTableOffset 0x20004000
{commands.strip()}
quit
""")
    run = subprocess.run(
        [renode, "--disable-gui", "--console", "--plain", str(script)],
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout, text=True,
        stdin=subprocess.DEVNULL,
    )
    if verbose:
        print(run.stdout)
    if run.returncode or "[ERROR]" in run.stdout:
        raise RuntimeError(f"Renode exited with {run.returncode}: {run.stdout[-1200:]}")
    values = re.findall(r"(?im)^[ \t]*0x([\da-f]{8})[ \t]*\r?$", run.stdout)
    return [int(value, 16) for value in values]
