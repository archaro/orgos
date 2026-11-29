#!/usr/bin/env python3
"""Audit the explicit high foreground / four low service boundary."""
import os
import re
import struct
import subprocess
import sys
from pathlib import Path


def require(condition, message):
    if not condition:
        raise ValueError(message)


def audit(prefix, elf, foreground, entry, adapters):
    def tool(name, *args):
        return subprocess.check_output([prefix+name, *map(str, args)],
            text=True, env={**os.environ, "LC_ALL": "C"})
    symbols, sizes = {}, {}
    for line in tool("nm", "-nS", elf).splitlines():
        p = line.split()
        if len(p) == 4:
            symbols[p[3]], sizes[p[3]] = int(p[0], 16), int(p[1], 16)
        elif len(p) == 3:
            symbols[p[2]] = int(p[0], 16)
    base = 0xffffff8000000000
    begin, end = symbols["__runtime_start"], symbols["__runtime_end"]
    require(base < begin < end <= begin+2048, "invalid registered region")
    require(begin-base == symbols["__runtime_lma"], "foreground LMA")
    services = symbols["kernel_runtime_services"]
    require(services-base == symbols["__runtime_services_lma"], "table LMA")
    blob = Path(elf).read_bytes()
    sections = []
    for line in tool("objdump", "-h", elf).splitlines():
        p = line.split()
        if len(p) == 7 and p[0].isdigit():
            sections.append((int(p[3], 16), int(p[2], 16), int(p[5], 16)))
    def words(va, count):
        for start, size, offset in sections:
            if start <= va and va+count*8 <= start+size:
                return struct.unpack_from("<"+str(count)+"Q", blob,
                                          offset+va-start)
        raise ValueError("unplaced runtime data")
    low_names = ["runtime_usb", "runtime_midi", "runtime_poll",
                 "runtime_delay"]
    expected = tuple(symbols[n] for n in low_names)
    require(words(services, 4) == expected,
            "invalid initialized service table")
    require(all(symbols["__text_start"] <= p < symbols["__fixed_text_lma"]
                for p in expected), "service entries are not low code")
    manifest = words(symbols["kernel_runtime_manifest"], 23)
    require(manifest[:7] == (begin, end, symbols["kernel_runtime_start"],
        symbols["kernel_runtime_entry_site"], services,
        symbols["__runtime_lma"], symbols["__runtime_services_lma"]),
        "runtime layout manifest")
    observed = tuple(symbols["runtime_after_"+n]
                     for n in ["usb", "midi", "poll", "delay"])
    require(manifest[11:15] == observed and manifest[15:19] == expected and
            manifest[19:23] == tuple(symbols[n+"_site"] for n in low_names),
            "runtime boundary manifest")
    instructions = []
    for line in tool("objdump", "-d", elf).splitlines():
        m = re.fullmatch(r"\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\S+)\s*(.*)",
                         line)
        if m:
            instructions.append((int(m[1], 16), m[3], m[4]))
    code = [i for i in instructions if symbols["kernel_runtime_iteration"]
            <= i[0] < end]
    require(len(code)*4 == end-symbols["kernel_runtime_iteration"],
            "undecoded high C foreground")
    allowed = {"stp", "ldp", "ldr", "str", "mov", "adrp", "add", "adr",
               "blr", "and", "tbnz", "bl", "b", "ret", "nop"}
    calls = []
    for pc, op, args in code:
        require(op in allowed, f"unreviewed foreground instruction: {op}")
        if op == "blr": calls.append((pc, args))
        if op == "bl":
            require(int(args.split()[0], 16) ==
                    symbols["kernel_runtime_iteration"], "external direct BL")
        if op in {"b", "tbnz"}:
            target = int(args.split(",")[-1].strip().split()[0], 16)
            require(begin <= target < end, "foreground branch escapes")
        if op == "adrp":
            require(int(args.split(",")[1].strip().split()[0], 16) ==
                    services & ~4095, "unexpected high global reference")
        if op == "mov": require(not args.startswith("sp,"), "SP assignment")
    require(len(calls) == 4 and
            tuple(pc+4 for pc, _ in calls) == manifest[7:11],
            "compiler service return sites changed")
    require([args for _, args in calls] == ["x0", "x21", "x0", "x1"],
            "service call register flow changed")
    normalized = [re.sub(r"\s+", " ", args) for _, _, args in code]
    for required in ["x0, x21, [x20]", "x0, [x20, #16]", "x1, [x20, #24]"]:
        require(required in normalized, "service-table load flow changed")
    relocs, active = [], False
    for line in tool("readelf", "-rW", foreground).splitlines():
        if line.startswith("Relocation section"):
            active = "'.rela.foreground.text'" in line
        if active and "R_AARCH64" in line:
            p = line.split(); relocs.append((p[2], p[4]))
    wanted = [("R_AARCH64_ADR_PREL_PG_HI21", "kernel_runtime_services"),
              ("R_AARCH64_ADD_ABS_LO12_NC", "kernel_runtime_services"),
              ("R_AARCH64_CALL26", "kernel_runtime_iteration")]
    wanted += [("R_AARCH64_ADR_PREL_LO21", "runtime_after_"+n)
               for n in ["usb", "midi", "poll", "delay"]]
    require(sorted(relocs) == sorted(wanted), "unexpected C dependency")
    # The entry has one reviewed low callback literal. No direct far branch.
    require(words(symbols["runtime_complete_address"], 1) ==
            (symbols["kernel_runtime_complete"],), "commit callback literal")
    high_entry = [i for i in instructions if begin <= i[0] <
                  symbols["runtime_complete_address"]]
    require([op for _, op, _ in high_entry] ==
            ["mov", "adr", "mov", "ldr", "blr", "mov", "mov", "mov",
             "b", "nop"],
            "unreviewed high-entry instructions")
    require(high_entry[4][2] == "x16" and
            int(high_entry[8][2].split()[0], 16) ==
            symbols["kernel_foreground_loop"], "high-entry call/branch flow")
    require(symbols["__text_start"] <= symbols["kernel_runtime_complete"] <
            symbols["__fixed_text_lma"], "commit callback is not low code")
    jump = [i for i in instructions if symbols["kernel_runtime_jump"] <= i[0]
            < symbols["kernel_runtime_jump"]+sizes["kernel_runtime_jump"]]
    require(jump[-1][1:] == ("br", "x16") and
            not any(op in {"bl", "blr", "ret", "ldr", "ldp"}
                    or args.startswith("sp,") for _, op, args in jump),
            "one-way bridge acquired stack/return dependency")
    drivers = ["usb_service", "console_midi_service", "console_poll",
               "timer_delay_ms"]
    for name, driver in zip(low_names, drivers):
        low = [i for i in instructions if symbols[name] <= i[0] <
               symbols[name]+sizes[name]]
        targets = [int(args.split()[0], 16) for _, op, args in low
                   if op == "bl"]
        require(targets == [symbols[driver]], "low adapter dependency changed")
        require(any(pc == symbols[name+"_site"] and op == "adr"
                    for pc, op, _ in low), "missing low entry observation")
    print("Foreground boundary audit: PASS "
          "(4 typed low calls, exact high returns)")


if __name__ == "__main__":
    try:
        audit(*sys.argv[1:])
    except (ValueError, KeyError, OSError,
            subprocess.CalledProcessError) as err:
        sys.exit(f"Foreground audit FAILED: {err}")
