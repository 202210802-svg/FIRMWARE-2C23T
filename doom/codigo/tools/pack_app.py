#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Builds DOOM.APP (the program with its overlays behind the header that OpenScope-2C23T
checks, src/doom_launch.h) and an empty SAVE.DAT for the FNIRSI 2C23T."""

import argparse
import pathlib
import struct
import subprocess
import zlib

LOAD = 0x20008000
LIMIT = 0x20034000   # DOOM_APP_LIMIT: the loader's own stack is above it
SAVE_SIZE = 64 * 1024


def main():
    ap = argparse.ArgumentParser()
    for a in ("nm", "elf", "bin", "code", "out"):
        ap.add_argument("--" + a, required=True)
    a = ap.parse_args()
    sym = {}
    for line in subprocess.run([a.nm, a.elf], capture_output=True, text=True, check=True).stdout.splitlines():
        f = line.split()
        if len(f) == 3:
            sym[f[2]] = int(f[0], 16)
    prog = bytearray(pathlib.Path(a.bin).read_bytes())
    at = sym["__code_load"] - LOAD
    if len(prog) > at:
        raise SystemExit("the program runs into its overlays")
    prog += bytes(at - len(prog)) + pathlib.Path(a.code).read_bytes()
    prog += bytes(-len(prog) % 4)
    end = LOAD + len(prog)
    if end > min(LIMIT, sym["__hi_start"]):
        raise SystemExit(f"DOOM.APP ends at {end:#x}, over {min(LIMIT, sym['__hi_start']):#x}")
    stack, reset = struct.unpack_from("<II", prog)
    if stack != sym["__stack_top"] or reset | 1 != sym["Reset_Handler"] | 1:
        raise SystemExit("the program does not start with its vector table")
    head = struct.pack("<8s6I", b"2C23DOOM", 1, LOAD, len(prog), zlib.crc32(prog), stack, reset | 1)
    out = pathlib.Path(a.out)
    (out / "DOOM.APP").write_bytes(head + prog)
    (out / "SAVE.DAT").write_bytes(b"\xff" * SAVE_SIZE)
    print(f"DOOM.APP {len(head + prog)} B, SRAM {LOAD:#x}-{end:#x}, "
          f"caches {sym['__hi_start']:#x}-{sym['__hi_end']:#x}")


main()
