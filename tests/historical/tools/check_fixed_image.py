#!/usr/bin/env python3
"""Inspect the fixed component and physical Pi image; no ELF loading."""
import collections
import os
import re
import struct
import subprocess
import sys
from pathlib import Path

BASE = 0xffffff8000000000
LOAD = 0x80000


def require(condition, message):
    if not condition:
        raise ValueError(message)


def audit(prefix, elf, obj, image=None):
    def tool(name, *args):
        result = subprocess.run([prefix + name, *args], text=True,
                                capture_output=True, check=True,
                                env={**os.environ, "LC_ALL": "C"})
        require(not result.stderr, f"{name}: {result.stderr.strip()}")
        return result.stdout

    symbols = {}
    for line in tool("nm", "-n", str(elf)).splitlines():
        match = re.fullmatch(r"([0-9a-f]+) \w (\S+)", line)
        if match:
            symbols[match[2]] = int(match[1], 16)
    require("EXEC" in tool("readelf", "-hW", str(elf)), "ELF is not EXEC")
    require(re.search(r"Entry point address:\s*0x80000\b",
                      tool("readelf", "-hW", str(elf))),
            "wrong firmware entry")
    require(symbols["_start"] == symbols["__bootstrap_start"] == LOAD,
            "bootstrap entry moved")
    require(LOAD < symbols["__kernel_end"] <= 0x200000,
            "physical kernel reservation exceeds initial mapping")
    sections = {}
    current = None
    for line in tool("objdump", "-h", str(elf)).splitlines():
        match = re.fullmatch(
            r"\s*\d+\s+(\S+)\s+([0-9a-f]+)\s+([0-9a-f]+)\s+"
            r"([0-9a-f]+)\s+([0-9a-f]+)\s+2\*\*(\d+)", line)
        if match:
            current = match[1]
            sections[current] = dict(size=int(match[2], 16),
                va=int(match[3], 16), pa=int(match[4], 16),
                offset=int(match[5], 16), align=1 << int(match[6]))
        elif current:
            sections[current]["flags"] = set(line.strip().split(", "))
            current = None
    expected = {".bootstrap", ".text", ".fixed_text", ".el0_text",
        ".rodata", ".fixed_ro", ".fixed_data", ".data", ".bss",
        ".stack", ".el0_stack", ".el0_stack1"}
    allocated = {n: s for n, s in sections.items() if "ALLOC" in s["flags"]}
    require(set(allocated) == expected, "unexpected allocated section")
    require(not any("got" in n or "dynamic" in n or "plt" in n
                    for n in sections), "GOT/dynamic/PLT dependency")
    require(not tool("nm", "-u", str(elf)).strip(), "undefined ELF symbol")
    require("R_AARCH64" not in tool("readelf", "-rW", str(elf)),
            "unresolved runtime relocation")

    segments = []
    for line in tool("readelf", "-lW", str(elf)).splitlines():
        p = line.split()
        if p and p[0] == "LOAD":
            off, va, pa, files, memory = (int(x, 16) for x in p[1:6])
            flags, align = "".join(p[6:-1]), int(p[-1], 16)
            require(align >= 4096 and not align & (align - 1) and
                    off % align == va % align, "invalid segment alignment")
            require(files <= memory and LOAD <= pa and
                    memory <= symbols["__kernel_end"] - pa,
                    "invalid physical LOAD segment")
            require(flags in {"R", "RE", "RW"}, "invalid LOAD permissions")
            segments.append(dict(offset=off, va=va, pa=pa, files=files,
                                 memory=memory, flags=flags))
    require(len(segments) == 7, "unexpected LOAD segment count")
    require([p["va"] for p in segments] ==
            sorted(p["va"] for p in segments), "LOAD VMAs are not ordered")
    physical = sorted(segments, key=lambda p: p["pa"])
    for a, b in zip(physical, physical[1:]):
        require(a["pa"] + a["memory"] <= b["pa"],
                "overlapping physical LOAD segments")

    payloads = []
    elf_bytes = Path(elf).read_bytes()
    for name, s in allocated.items():
        high = name.startswith(".fixed_")
        require(s["va"] == s["pa"] + (BASE if high else 0),
                f"{name}: VMA/LMA offset mismatch")
        require(LOAD <= s["pa"] and
                s["size"] <= symbols["__kernel_end"] - s["pa"],
                f"{name}: outside physical reservation")
        executable = name in {".bootstrap", ".text", ".fixed_text",
                              ".el0_text"}
        readonly = executable or name in {".rodata", ".fixed_ro"}
        flags = "RE" if executable else "R" if readonly else "RW"
        require(("CODE" in s["flags"]) == executable and
                ("READONLY" in s["flags"]) == readonly,
                f"{name}: section permissions")
        owners = [p for p in segments if p["va"] <= s["va"] and
                  s["va"] + s["size"] <= p["va"] + p["memory"] and
                  s["pa"] - p["pa"] == s["va"] - p["va"]]
        require(len(owners) == 1 and owners[0]["flags"] == flags,
                f"{name}: LOAD mapping/permissions mismatch")
        if high:
            require(s["size"] == 4096 and s["align"] == 4096 and
                    not (s["va"] | s["pa"]) & 4095,
                    f"{name}: page alignment/size")
        if "CONTENTS" in s["flags"]:
            p = owners[0]
            require(s["offset"] - p["offset"] == s["va"] - p["va"] and
                    s["offset"] + s["size"] <= p["offset"] + p["files"],
                    f"{name}: file placement mismatch")
            payloads.append(s)
        else:
            require(name in {".bss", ".stack", ".el0_stack", ".el0_stack1"},
                    "unexpected NOBITS section")

    for name, low, high in [(".fixed_text", "__fixed_text_lma",
                            "__fixed_text_start"),
                           (".fixed_ro", "__fixed_ro_lma", "__fixed_ro_start"),
                           (".fixed_data", "__fixed_rw_lma",
                            "__fixed_rw_start")]:
        require(sections[name]["pa"] == symbols[low] and
                sections[name]["va"] == symbols[high],
                f"{name}: physical symbol contract")
    require(symbols["__text_end"] == sections[".fixed_text"]["pa"] + 4096,
            "physical text policy does not include fixed code")
    require(symbols["__rodata_end"] == sections[".fixed_ro"]["pa"] + 4096,
            "physical rodata policy does not include fixed constants")
    require(symbols["__data_start"] == sections[".fixed_data"]["pa"] and
            symbols["__data_end"] <= symbols["__bss_start"],
            "physical data/BSS contract")
    require(symbols["__stack_top"] - symbols["__stack_bottom"] == 16384,
            "kernel stack size changed")

    def bytes_at(name):
        for s in allocated.values():
            if s["va"] <= symbols[name] < s["va"] + s["size"]:
                return s["offset"] + symbols[name] - s["va"]
        raise ValueError(f"unplaced symbol: {name}")

    require(symbols["mmu_fixed_inputs"] == sections[".fixed_ro"]["va"] and
            symbols["mmu_fixed_output"] == sections[".fixed_data"]["va"],
            "controlled data symbol placement")
    require(struct.unpack_from("<3Q", elf_bytes, bytes_at("mmu_fixed_inputs"))
            == (0x13579bdf2468ace0, 6, 7), "RO payload")
    require(struct.unpack_from("<3Q", elf_bytes, bytes_at("mmu_fixed_output"))
            == (0x13579bdf2468ace0, 0, 0xfedcba9876543210), "RW payload")
    manifest_names = ["__fixed_text_start", "__fixed_code_end",
        "mmu_fixed_outer", "mmu_fixed_outer_site", "mmu_fixed_middle_site",
        "mmu_fixed_leaf_site", "mmu_fixed_outer", "__fixed_code_end",
        "mmu_fixed_middle", "mmu_fixed_outer", "mmu_fixed_leaf",
        "mmu_fixed_middle", "mmu_c_call_return", "mmu_fixed_inputs",
        "mmu_fixed_output"]
    words = [symbols[n] for n in manifest_names]
    for n in ["__fixed_text_lma", "__fixed_ro_lma", "__fixed_rw_lma"]:
        words.extend([symbols[n], symbols[n] + 4096])
    require(struct.unpack_from("<21Q", elf_bytes,
                               bytes_at("mmu_fixed_link_layout")) ==
            tuple(words),
            "link-time manifest VMA/LMA values")

    names = ["mmu_fixed_leaf", "mmu_fixed_middle", "mmu_fixed_outer"]
    start, end = symbols["__fixed_text_start"], symbols["__fixed_code_end"]
    starts = [symbols[n] for n in names]
    require(start == starts[0] < starts[1] < starts[2] < end and
            end - start <= 2048, "fixed code partition")
    instructions = []
    for line in tool("objdump", "-d", str(elf)).splitlines():
        m = re.fullmatch(r"\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\S+)\s*(.*)",
                         line)
        if m and start <= int(m[1], 16) < end:
            instructions.append((int(m[1], 16), m[3], m[4]))
    require(len(instructions) * 4 == end - start, "undecoded fixed code")
    allowed = {"mul", "sub", "add", "stp", "ldp", "str", "ldr",
               "mov", "adr", "adrp", "bl", "ret", "nop"}
    calls, sites, data_pages, frames = [], set(), [], []
    rets = 0
    for pc, op, args in instructions:
        require(op in allowed, f"unreviewed fixed instruction {pc:x}: {op}")
        if op == "bl":
            calls.append((max(i for i, a in enumerate(starts) if a <= pc),
                          int(args.split()[0], 16)))
        if op == "adr":
            require(int(args.split(",")[1].strip().split()[0], 16) == pc,
                    "non-self fixed ADR")
            sites.add(pc)
        if op == "adrp":
            data_pages.append(int(args.split(",")[1].strip().split()[0], 16))
        if op == "ret": rets += 1
        if op in {"ldr", "ldp", "str", "stp"}:
            require("[" in args, "unexpected fixed literal load")
        require(not (op == "mov" and args.startswith("sp,")),
                "fixed component assigns SP")
        if op == "sub" and args.startswith("sp, sp,"):
            frames.append(int(args.split("#")[1], 0))
        if op == "stp" and "[sp, #-" in args:
            frames.append(int(args.split("#-")[1].split("]")[0], 0))
    require(calls == [(1, starts[0]), (2, starts[1])],
            "fixed call graph escapes/changed")
    require(sites == {symbols[n + "_site"] for n in names} and rets == 3,
            "fixed observations/returns")
    require(collections.Counter(data_pages) == collections.Counter(
        [symbols["mmu_fixed_inputs"]] * 2 + [symbols["mmu_fixed_output"]]),
        "fixed ADRP targets do not match high data")
    require(len(frames) == 3 and all(n % 16 == 0 for n in frames) and
            sum(frames) <= 512, "fixed C stack budget")
    relocs, active = [], False
    for line in tool("readelf", "-rW", str(obj)).splitlines():
        if line.startswith("Relocation section"):
            active = "'.rela.fixed.text'" in line
        if active and "R_AARCH64_" in line:
            fields = line.split()
            require(fields[-1] == "0", "nonzero fixed relocation addend")
            relocs.append((fields[2], fields[4]))
    wanted = [("R_AARCH64_ADR_PREL_LO21", n + "_site") for n in names]
    wanted += [("R_AARCH64_CALL26", n) for n in names[:2]]
    for section in [".fixed.rodata", ".fixed.rodata", ".fixed.data"]:
        wanted += [("R_AARCH64_ADR_PREL_PG_HI21", section),
                   ("R_AARCH64_ADD_ABS_LO12_NC", section)]
    require(sorted(relocs) == sorted(wanted) and
            not tool("nm", "-u", str(obj)).strip(),
            "fixed object dependency/relocation changed")

    if image:
        raw = Path(image).read_bytes()
        span = max(s["pa"] + s["size"] for s in payloads) - LOAD
        require(len(raw) == span <= 0x180000, "raw image span/gap mismatch")
        for s in payloads:
            offset = s["pa"] - LOAD
            require(raw[offset:offset+s["size"]] ==
                    elf_bytes[s["offset"]:s["offset"]+s["size"]],
                    "raw image bytes differ at physical load offset")
    return end - start


if __name__ == "__main__":
    try:
        prefix, elf, obj, *raw = sys.argv[1:]
        require(len(raw) <= 1, "usage: prefix ELF component.o [kernel8.img]")
        size = audit(prefix, elf, obj, raw[0] if raw else None)
        print(f"Fixed link {'ELF/image' if raw else 'ELF'} audit: PASS "
              f"({size} code bytes, explicit high VMA/low LMA)")
    except (ValueError, KeyError, OSError,
            subprocess.CalledProcessError) as err:
        sys.exit(f"Fixed link audit FAILED: {err}")
