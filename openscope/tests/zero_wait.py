#!/usr/bin/env python3
"""tools/check_zero_wait.py finds slow flash used while the flash is written."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import check_zero_wait as check  # noqa: E402

GOOD = """
08008000 <settings_write>:
 8008000: f000 f802    \tbl\t0x8008008 <erase> @ imm = #0x4
 8008004: 4770         \tbx\tlr

08008008 <erase>:
 8008008: f648 0000    \tmovw\tr0, #0x8800
 800800c: f6c0 0000    \tmovt\tr0, #0x800
 8008010: 4770         \tbx\tlr

08008014 <fw_sector_commit>:
 8008014: 4770         \tbx\tlr

08008018 <TMR2_IRQHandler>:
 8008018: f7ff bff6    \tb.w\t0x8008008 <erase> @ imm = #-0x14
 800801c: d4d4         \tbmi\t0x8020100 <slow> @ imm = #-0x58

08020100 <slow>:
 8020100: 4770         \tbx\tlr
"""


def found(listing):
    return check.problems(check.functions(listing), [0x08008019])[0]


assert found(GOOD) == []

# A handler that calls code beyond the border.
bad = found(GOOD.replace("b.w\t0x8008008 <erase>", "b.w\t0x8020100 <slow>"))
assert bad == ["0x8020100 TMR2_IRQHandler > slow"], bad

# The same through a function pointer, and a constant beyond the border.
bad = found(GOOD.replace("#0x8800", "#0x101").replace("#0x800\n", "#0x802\n"))
assert len(bad) == 1 and bad[0].startswith("0x8020100 ") and bad[0].endswith("erase > slow"), bad
bad = found(GOOD.replace("#0x8800", "#0x400").replace("#0x800\n", "#0x802\n"))
assert len(bad) == 1 and bad[0].startswith("constant 0x8020400 read by "), bad

# An instruction with one half on either side.
bad = found(GOOD + "\n0801fffe <across>:\n 801fffe: f2c4 0600    \tmovt\tr6, #0x4000\n")
assert len(bad) == 1 and "across the border at 0x801fffe" in bad[0], bad

# A writer that is gone, so that a renamed one cannot slip through.
bad = found(GOOD.replace("<fw_sector_commit>:", "<renamed>:"))
assert bad == ["fw_sector_commit is not in the image"], bad

print("zero-wait check: OK")
