#!/usr/bin/env python3
"""Early FDT guard arithmetic model and linked ordering, not ARM execution."""
from pathlib import Path
import struct
import subprocess
import sys

from build_support import build_dir

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools"))
from user_image import Elf

macros = subprocess.check_output([
    "aarch64-linux-gnu-gcc", "-E", "-dM", "-x", "c", "src/fdt_boot.h"],
    cwd=ROOT, text=True)
values = {line.split()[1]: int(line.split()[2], 0)
          for line in macros.splitlines() if line.startswith("#define FDT_")}
magic, header, maximum, limit = [values[n] for n in
    ("FDT_MAGIC", "FDT_HEADER_SIZE", "FDT_MAX_SIZE", "FDT_BOOT_LIMIT")]


def model(address, size=header, image_end=0x20d000, tag=magic):
  # Header accesses occur only after the same numeric firmware preconditions.
  if not address or address & 7 or address > limit - header:
    return False
  raw = struct.pack(">II", tag, size) + bytes(header - 8)
  observed_tag, length = struct.unpack_from(">II", raw)
  if observed_tag != magic or length < header or length > maximum:
    return False
  if length > limit - address:
    return False
  return address >= image_end or address + length <= 0x80000


assert model(0x1000)
assert model(0x20d000)
assert model(0x80000 - header)
assert not model(0x80000 - header, header + 1)
assert not model(0x80000)
assert not model(0x20d000 - 8)
assert not model(0)
assert not model(0x1001)
assert not model(limit - header + 8)
assert model(limit - header)
assert not model(limit - header, header + 1)
assert not model(0x300000, header - 1)
assert not model(0x300000, maximum + 1)
assert not model(0x300000, tag=0xedfe0dd0)
assert not model((1 << 64) - 8)
elf = Elf(ROOT / build_dir() / "kernel8.elf", 2)
for boundary in range(0x200000, elf.symbol("__image_capacity") + 1, 0x200000):
  assert model(boundary, image_end=boundary)
  assert not model(boundary - 8, image_end=boundary)
elf = Elf(ROOT / build_dir() / "kernel8.elf", 2)
start, checked, content = [elf.symbol(n) for n in
    ("_start", "boot_fdt_checked", "__bootstrap_content_end")]
assert start < checked < content <= start + 4096
# The first BSS store occurs after the checked label, as verified in disassembly.
disassembly = subprocess.check_output([
    "aarch64-linux-gnu-objdump", "-d", "--section=.bootstrap",
    str(ROOT / build_dir() / "kernel8.elf")], text=True)
first_clear = next(line for line in disassembly.splitlines()
                   if "str\txzr" in line)
assert int(first_clear.split(":", 1)[0], 16) >= checked
assert "rev\tw0, w0" in disassembly and "rev\tw1, w1" in disassembly
print("PASS: FDT extent/overlap arithmetic model and linked pre-clear ordering; "
      "bootstrap instructions were not executed")
