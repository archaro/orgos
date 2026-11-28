#!/usr/bin/env python3
"""Reject altered service pointers, return sites and code boundaries."""
import importlib.util
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("runtime_audit",
    Path(__file__).resolve().parents[1] / "tools/check_runtime.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def main():
    prefix, elf, foreground, entry, adapters = sys.argv[1:]
    blob = Path(elf).read_bytes()
    symbols = {}
    names = subprocess.check_output([prefix+"nm", "-n", elf], text=True)
    for line in names.splitlines():
        p = line.split()
        if len(p) == 3: symbols[p[2]] = int(p[0], 16)
    sections = []
    headers = subprocess.check_output([prefix+"objdump", "-h", elf], text=True)
    for line in headers.splitlines():
        p = line.split()
        if len(p) == 7 and p[0].isdigit():
            sections.append((int(p[3], 16), int(p[2], 16), int(p[5], 16)))
    def offset(va):
        for start, size, off in sections:
            if start <= va < start+size: return off+va-start
        raise AssertionError("unplaced symbol")
    with tempfile.TemporaryDirectory(prefix="orgos-runtime-") as directory:
        bad = Path(directory) / "bad.elf"
        def reject(data, obj=foreground):
            bad.write_bytes(data)
            try: module.audit(prefix, bad, obj, entry, adapters)
            except ValueError: return
            raise AssertionError("invalid runtime artifact accepted")
        data = bytearray(blob)
        struct.pack_into("<Q", data,
                         offset(symbols["kernel_runtime_services"]),
                         0xffffff8000000000+symbols["runtime_usb"])
        reject(data)
        data = bytearray(blob)
        struct.pack_into("<Q", data,
                         offset(symbols["kernel_runtime_manifest"])+7*8,
                         symbols["runtime_after_usb"]+4)
        reject(data)
        data = bytearray(blob)
        struct.pack_into("<I", data, offset(symbols["kernel_runtime_jump"]),
                         0x9100001f)  # MOV SP,x0 violates the handoff.
        reject(data)
        data = bytearray(blob)
        struct.pack_into("<Q", data,
                         offset(symbols["runtime_complete_address"]),
                         symbols["runtime_usb"])
        reject(data)
        changed = Path(directory) / "bad.o"
        subprocess.check_call([prefix+"objcopy", "--redefine-sym",
            "kernel_runtime_services=unreviewed_dependency",
            foreground, changed])
        reject(blob, changed)
    print("Foreground artifact rejection: PASS (5 cases)")


if __name__ == "__main__": main()
