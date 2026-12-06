#!/usr/bin/env python3
"""Turn ROM addresses into function names, including static functions, using pokeemerald.elf.
Usage (from the pokeemerald folder):  python3 tools/addr2name.py 0x08012345 0x08067891 ..."""
import os
import subprocess
import sys

nm = os.path.join(os.environ.get("DEVKITARM", "/opt/devkitpro/devkitARM"), "bin", "arm-none-eabi-nm")
out = subprocess.run([nm, "-n", "pokeemerald.elf"], capture_output=True, text=True, check=True).stdout

symbols = []
for line in out.splitlines():
    parts = line.split()
    if len(parts) == 3 and parts[1] in "tTdDrR" and parts[0].startswith("08"):
        symbols.append((int(parts[0], 16), parts[2]))
symbols.sort()

for arg in sys.argv[1:]:
    target = int(arg, 16) & ~1   # Thumb code addresses are odd
    best = None
    for addr, name in symbols:
        if addr <= target:
            best = (addr, name)
        else:
            break
    if best:
        print(f"{arg} -> {best[1]} (+0x{target - best[0]:X})")
    else:
        print(f"{arg} -> (not code)")