#!/usr/bin/env python3
"""Fail closed on unreviewed H2.6f6 AArch64 code generation (no packages)."""
import re
import subprocess
import sys


def output(tool, *args):
    return subprocess.check_output([prefix + tool, *args], text=True)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def audit():
    symbols = {}
    for line in output("nm", "-n", elf).splitlines():
        match = re.fullmatch(r"([0-9a-f]+) \w (\S+)", line)
        if match:
            symbols[match[2]] = int(match[1], 16)
    names = ["mmu_c_leaf", "mmu_c_middle", "mmu_c_outer"]
    starts = [symbols[n] for n in names]
    begin, end = symbols["__c_island_start"], symbols["__c_island_end"]
    require(begin == starts[0] < starts[1] < starts[2] < end,
            "island function order/bounds changed")
    require(end - begin <= 2048, "island too large")
    sites = {symbols[n + "_site"] for n in names}
    instructions = []
    pattern = r"\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\S+)\s*(.*)"
    for line in output("objdump", "-d", elf).splitlines():
        match = re.fullmatch(pattern, line)
        if match and begin <= int(match[1], 16) < end:
            instructions.append((int(match[1], 16), match[3], match[4]))
    require(len(instructions) * 4 == end - begin,
            "undecoded code/data in island")
    allowed = {"mul", "sub", "add", "stp", "ldp", "str", "ldr",
               "mov", "adr", "bl", "ret", "nop"}
    calls, adrs, rets = [], set(), 0
    frames = []
    for pc, mnemonic, operands in instructions:
        require(mnemonic in allowed,
                f"unreviewed instruction {pc:x}: {mnemonic}")
        require(not re.search(r"\b[vsdq][0-9]+\b", operands), "SIMD register")
        if mnemonic == "adr":
            target = int(operands.split(",")[1].strip().split()[0], 16)
            require(pc in sites and target == pc, "non-self ADR")
            adrs.add(pc)
        if mnemonic == "bl":
            target = int(operands.split()[0], 16)
            owner = max(i for i, start in enumerate(starts) if start <= pc)
            calls.append((owner, target))
        if mnemonic == "ret":
            require(not operands or operands == "x30", "unreviewed return")
            rets += 1
        if mnemonic in {"ldr", "ldp", "str", "stp"}:
            require("[" in operands, "literal memory load")
        if mnemonic == "mov" and operands.startswith("sp,"):
            raise ValueError("SP assignment in island")
        if mnemonic == "sub" and operands.startswith("sp, sp,"):
            frames.append(int(operands.split("#")[1], 0))
        if mnemonic == "stp" and "[sp, #-" in operands:
            frames.append(int(operands.split("#-")[1].split("]")[0], 0))
    require(calls == [(1, starts[0]), (2, starts[1])],
            "internal call chain escapes/changed (including veneers)")
    require(adrs == sites and rets == 3, "missing PC observations/returns")
    require(len(frames) == 3 and all(n % 16 == 0 for n in frames)
            and sum(frames) <= 512, "unreviewed stack frames/headroom")

    # Only relative self-PC observations and the two named internal calls
    # may need text relocations. No globals/GOT/absolute pointers/literals.
    in_text = False
    relocations = []
    for line in output("readelf", "-rW", obj).splitlines():
        if line.startswith("Relocation section"):
            in_text = "'.rela.h2_c.text'" in line
        if in_text and "R_AARCH64_" in line:
            parts = line.split()
            relocations.append((parts[2], parts[4]))
    expected = [("R_AARCH64_ADR_PREL_LO21", n + "_site") for n in names]
    expected += [("R_AARCH64_CALL26", n) for n in names[:2]]
    require(sorted(relocations) == sorted(expected),
            "unreviewed island relocation or external dependency")
    require(not output("nm", "-u", obj).strip(), "undefined island dependency")
    print(f"C island code/relocations: PASS ({end-begin} bytes, "
          f"3 C functions, 2 internal BLs, {sum(frames)} stack bytes)")


if __name__ == "__main__":
    try:
        prefix, elf, obj = sys.argv[1:]
        audit()
    except (ValueError, KeyError, subprocess.CalledProcessError) as error:
        sys.exit(f"C island audit FAILED: {error}")
