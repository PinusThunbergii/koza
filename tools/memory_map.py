"""The T1 memory map for Python: the MEM_* names of platform/bes3005/memory_map.h."""
from pathlib import Path
import re

HEADER = Path(__file__).resolve().parents[1] / "platform/bes3005/memory_map.h"


def load(path=HEADER):
    names = {}
    for name, value in re.findall(r"^#define (MEM_\w+) (0x[0-9a-fA-F]+|\d+)\s*$", path.read_text(), re.M):
        names[name] = int(value, 0)
    return names


MEM = load()
