#!/usr/bin/env python3
"""Check that nothing needs the slow flash while the flash is being written.

With 224 KiB of SRAM the AT32F403A reads its first 128 KiB of flash without
wait states. Artery's errata sheet ES0002 (AT32F403A/407, "Erasing NZW during
code execution causes program exception") asks for the erase code to be in that
part or in RAM, because an erase further up breaks instruction fetches there.
Settings and updates are erased and programmed further up, partly with
interrupts on. So every function that writes the flash and every interrupt
handler, with all they call and the constants they read, has to sit below the
border. No instruction may lie across the border either.

    check_zero_wait.py <firmware.elf>
"""
import os
import re
import subprocess
import sys

BORDER = 0x08020000
FLASH_END = 0x08100000
# The updater's slots, the boot logo and the settings are written or read on
# purpose: their code waits for the erase to end.
DATA_START = 0x08040000
WRITERS = ("settings_write", "fw_sector_commit")
INSTRUCTION = re.compile(r"^\s*([0-9a-f]+):\s+((?:[0-9a-f]{4} ?)+)\s*(.*)$")
SYMBOL = re.compile(r"^([0-9a-f]+) <(.+)>:$")
BRANCH = re.compile(r"^(b|bl|b\.w|b[a-z]{2}(?:\.w)?|cbn?z)\s.*?0x([0-9a-f]+)")
PADDING = ["d4d4"]  # what lld puts between sections; reads as a branch
HALF = re.compile(r"^(movw|movt)\s+(r\d+|lr),\s*#(0x[0-9a-f]+|\d+)")


def functions(text):
    """{address: (name, [(address, size, text)])} from an objdump listing."""
    out, body = {}, None
    for line in text.splitlines():
        head = SYMBOL.match(line)
        if head:
            body = []
            out[int(head[1], 16)] = (head[2], body)
            continue
        ins = INSTRUCTION.match(line)
        if ins and body is not None and ins[2].split() != PADDING:
            body.append((int(ins[1], 16), 2 * len(ins[2].split()), ins[3].replace("\t", " ")))
    return out


def references(body):
    """Addresses a function branches to, and flash addresses it builds."""
    targets, constants, low = set(), set(), {}
    for _, _, text in body:
        branch = BRANCH.match(text)
        if branch:
            targets.add(int(branch[2], 16))
        half = HALF.match(text)
        if half:
            value = int(half[3], 0)
            if half[1] == "movw":
                low[half[2]] = value
            elif half[2] in low:
                constants.add(value << 16 | low[half[2]])
    return targets, {c for c in constants if 0x08000000 <= c < FLASH_END}


def problems(funcs, vectors, border=BORDER):
    """What is on the wrong side of the border, and every function looked at."""
    starts = sorted(funcs)
    names = {name: addr for addr, (name, _) in funcs.items()}

    def owner(addr):
        found = None
        for start in starts:
            if start > addr:
                break
            found = start
        body = funcs[found][1] if found is not None else ()
        return found if body and addr < body[-1][0] + body[-1][1] else None

    found = []
    for _, body in funcs.values():
        for addr, size, text in body:
            if addr < border < addr + size:
                found.append(f"instruction across the border at {addr:#x}: {text}")
    todo = [(names[w], w) for w in WRITERS if w in names]
    found += [f"{w} is not in the image" for w in WRITERS if w not in names]
    todo += [(v & ~1, funcs[v & ~1][0]) for v in vectors if v & ~1 in funcs]
    seen = {}
    while todo:
        addr, path = todo.pop()
        if addr in seen:
            continue
        seen[addr] = path
        if addr >= border:
            found.append(f"{addr:#x} {path}")
        targets, constants = references(funcs[addr][1])
        for target in targets | {c & ~1 for c in constants}:
            start = owner(target)
            if start is not None and start != addr:
                todo.append((start, f"{path} > {funcs[start][0]}"))
        found += [f"constant {c:#x} read by {path}" for c in constants
                  if border <= c < DATA_START and owner(c & ~1) is None]
    return found, seen


def main():
    elf = sys.argv[1]
    dump = os.environ.get("OBJDUMP", "llvm-objdump")
    text = subprocess.check_output([dump, "-d", elf], text=True)
    funcs = functions(text)
    raw = subprocess.check_output([dump, "-s", "-j", ".isr_vector", elf], text=True)
    words = []
    for line in raw.splitlines():
        cells = re.match(r"^ [0-9a-f]+ ((?:[0-9a-f]{8} ?){1,4})", line)
        if cells:
            words += [int.from_bytes(bytes.fromhex(c), "little") for c in cells[1].split()]
    handlers = words[16:]
    found, seen = problems(funcs, handlers)
    if found:
        sys.exit("BLOCKED: used while the flash is written, but beyond 0x%08x:\n  %s"
                 % (BORDER, "\n  ".join(sorted(found))))
    print(f"{len(seen)} functions for interrupts and flash writes, all in zero-wait flash")


if __name__ == "__main__":
    main()
