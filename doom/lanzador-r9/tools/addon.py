#!/usr/bin/env python3
"""r9 = r7, byte for byte, with the DOOM launcher behind it.
addon.py r7.elf r7.bin out.bin compile.flags r7/src"""
import hashlib, struct, subprocess, sys, os
elf, r7bin, out = sys.argv[1:4]
APP = 0x08007000
HOOKS = [ # address in r7, its instruction there, new target, linked call?
    (0x08030584, "04f0fdbc", "addon_menu_keys", 0),
    (0x08011DEC, "03f004fd", "addon_menu_hints", 1),
]
R7 = "6e3c088070bc945eccd800317159dc0d9e0241ece0f0cbefd568cddc4ebad0e1"
data = bytearray(open(r7bin, "rb").read())
assert hashlib.sha256(data).hexdigest() == R7, "not the r7 that runs on the device"
base = (APP + len(data) + 0x7FF) & ~0x7FF            # on a flash page of its own
flags = open(sys.argv[4]).read().split("\n")[1:-1]
flags = [f for f in flags if not f.startswith("-DFIRMWARE")] + ["-ffunction-sections", "-Werror", "-I" + os.path.abspath(sys.argv[5])]
os.makedirs("build", exist_ok=True)
objs = []
for s in ("addon", "doom_launch"):
    subprocess.check_call(["clang", *flags, "-c", f"src/{s}.c", "-o", f"build/{s}.o"]); objs.append(f"build/{s}.o")
syms, dup = {}, set()
# readelf, not nm: constants lie in .text too, and only functions get the Thumb bit.
for l in subprocess.check_output(["llvm-readelf", "-sW", elf], text=True).splitlines():
    p = l.split()
    if len(p) != 8 or p[3] not in ("FUNC", "OBJECT"): continue
    n = p[7]
    if n in syms: dup.add(n)
    syms[n] = int(p[1], 16)
    assert p[3] != "FUNC" or syms[n] & 1, n
syms["r7_ui_overlay"] = 0x200002E4
syms["addon_error"] = 0x200320D4  # __bss_end of r7, below its stack
need = set()
have = set()
for o in objs:
    for l in subprocess.check_output(["llvm-nm", o], text=True).splitlines():
        p = l.split()
        (need if p[-2] == "U" else have).add(p[-1])
need -= have
assert not need & dup, need & dup
with open("build/addon.ld", "w") as f:
    f.write("".join(f"{n} = {syms[n]:#x};\n" for n in sorted(need)))
    f.write("SECTIONS { . = %#x; .text : { KEEP(*(.entry)) *(.text*) *(.rodata*) }\n"
            " .bad : { *(.data*) *(.bss*) *(COMMON) } ASSERT(SIZEOF(.bad) == 0, \"the add-on may not have variables\")\n"
            " /DISCARD/ : { *(.ARM.exidx*) *(.comment) } }\n" % base)
subprocess.check_call(["ld.lld", "-T", "build/addon.ld", "--gc-sections", "-e", "addon_menu_keys", "-u", "addon_menu_hints", *objs, "-o", "build/addon.elf"])
subprocess.check_call(["llvm-objcopy", "-O", "binary", "build/addon.elf", "build/addon.bin"])
blob = open("build/addon.bin", "rb").read()
at = {p[2]: int(p[0], 16) for p in map(str.split, subprocess.check_output(["llvm-nm", "build/addon.elf"], text=True).splitlines())}
for call, old, target, link in HOOKS:
    o = call - APP
    assert data[o:o + 4] == bytes.fromhex(old), data[o:o + 4].hex()
    d = at[target] - (call + 4); s = (d >> 24) & 1; i1 = (d >> 23) & 1; i2 = (d >> 22) & 1  # B.W (T4) or BL
    data[o:o + 4] = struct.pack("<HH", 0xF000 | s << 10 | (d >> 12) & 0x3FF, 0x9000 | link << 14 | (1 ^ i1 ^ s) << 13 | (1 ^ i2 ^ s) << 11 | (d >> 1) & 0x7FF)
assert data.count(b"v2026.12.10-r7") == 1, data.count(b"v2026.12.10-r7")
data = data.replace(b"v2026.12.10-r7", b"v2026.12.10-r9")
data += b"\xff" * (base - APP - len(data)) + blob
data += b"\xff" * (-len(data) % 4)
open(out, "wb").write(data)
print(f"add-on at {base:#x}, {len(blob)} B; image {len(data)} B; uses {sorted(need)}")
