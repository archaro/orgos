#!/usr/bin/env python3
"""Exercise rejection using corrupt copies of actual build artifacts."""
import importlib.util
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

# Import without leaving generated files in the user's tools directory.
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location(
    "fixed_audit", Path(__file__).resolve().parents[1] /
    "tools/check_fixed_image.py")
audit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(audit)


def main():
    prefix, elf, obj, raw = sys.argv[1:]
    original = Path(elf).read_bytes()
    image = Path(raw).read_bytes()
    passed = 0
    with tempfile.TemporaryDirectory(prefix="orgos-fixed-audit-") as directory:
        bad_elf = Path(directory) / "bad.elf"
        bad_raw = Path(directory) / "bad.img"
        bad_obj = Path(directory) / "bad.o"

        def reject(data=original, binary=image, component=obj):
            nonlocal passed
            bad_elf.write_bytes(data)
            bad_raw.write_bytes(binary)
            try:
                audit.audit(prefix, bad_elf, component, bad_raw)
            except ValueError:
                passed += 1
            else:
                raise AssertionError("corrupt artifact accepted")

        # ELF64 header/program headers: no loader or general parser needed.
        phoff = struct.unpack_from("<Q", original, 32)[0]
        phsize, count = struct.unpack_from("<HH", original, 54)
        loads = [phoff + i * phsize for i in range(count)
                 if struct.unpack_from("<I", original, phoff+i*phsize)[0] == 1]
        high = next(o for o in loads if
                    struct.unpack_from("<Q", original, o+16)[0] >= audit.BASE)
        high_pa = struct.unpack_from("<Q", original, high+24)[0]
        high_file = struct.unpack_from("<Q", original, high+8)[0]
        data = bytearray(original)
        struct.pack_into("<Q", data, 24, audit.LOAD+4)
        reject(data)  # Wrong firmware entry.
        data = bytearray(original)
        struct.pack_into("<Q", data, high+24, high_pa+4096)
        reject(data)  # Wrong component physical LMA.
        data = bytearray(original)
        struct.pack_into("<Q", data, high+24, audit.BASE+high_pa)
        reject(data)  # Accidental huge VMA-derived physical layout.
        data = bytearray(original)
        struct.pack_into("<I", data, high+4, 7)
        reject(data)  # Writable/executable LOAD segment.
        data = bytearray(original)
        struct.pack_into("<Q", data, high+48, 3)
        reject(data)  # Invalid program-header alignment.

        disassembly = subprocess.check_output(
            [prefix+"objdump", "-d", elf], text=True)
        import re
        instructions = []
        for line in disassembly.splitlines():
            m = re.fullmatch(
                r"\s*([0-9a-f]+):\s+([0-9a-f]{8})\s+(\S+)\s*(.*)", line)
            if m and audit.BASE+high_pa <= int(m[1], 16) < \
                    audit.BASE+high_pa+4096:
                instructions.append((int(m[1], 16), int(m[2], 16), m[3]))
        pc, word, _ = next(i for i in instructions if i[2] == "bl")
        data = bytearray(original)
        # An encodable branch to another high alias outside this component.
        target = audit.BASE + audit.LOAD
        changed = 0x94000000 | (((target-pc)//4) & 0x3ffffff)
        struct.pack_into("<I", data, high_file+pc-audit.BASE-high_pa, changed)
        reject(data)
        pc, word, _ = next(i for i in instructions if i[2] == "adrp")
        data = bytearray(original)
        struct.pack_into("<I", data, high_file+pc-audit.BASE-high_pa,
                         word ^ (1 << 29))
        reject(data)  # Incorrect high data address generation.
        bad = bytearray(image)
        bad[high_pa-audit.LOAD] ^= 1
        reject(binary=bad)  # Correct span, incorrect physical payload.
        reject(binary=image[:-4096])
        reject(binary=image+bytes(4096))
        subprocess.check_call([prefix+"objcopy", "--redefine-sym",
                               "mmu_fixed_leaf=unreviewed_target",
                               obj, bad_obj])
        reject(component=bad_obj)  # Changed object call relocation.
    print(f"Fixed ELF/image corruption rejection: PASS ({passed} cases)")


if __name__ == "__main__":
    main()
