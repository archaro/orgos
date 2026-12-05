#!/usr/bin/env python3
"""Audit acceptance ELF instructions/metadata and run C with a mock bridge."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from build_support import user_dir

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools"))
from user_image import Elf, acceptance_symbols  # noqa: E402

elf = Elf(ROOT / user_dir() / "application.elf", 2)
symbols = acceptance_symbols(elf)
text = elf.named[".text"]
code = elf.contents(text)


def instruction(name, relative=0):
  offset = symbols[name]["address"] - text[3] + relative
  return struct.unpack_from("<I", code, offset)[0]


assert instruction("acceptance_store") == 0xf900003f  # str xzr,[x1]
assert instruction("acceptance_load") == 0xf9400020   # ldr x0,[x1]
assert instruction("acceptance_branch") == 0xd61f0020  # br x1
assert instruction("acceptance_complete") == 0xd4200000  # sentinel BRK
assert instruction("acceptance_complete", -4) == 0xd4000001  # svc #0
assert instruction("acceptance_call_resume", -4) == 0xd4000001
assert instruction("acceptance_call_resume") == 0xd65f03c0  # ret
assert instruction("acceptance_entry") & 0xfc000000 == 0x94000000  # bl
multiply = elf.symbol("multiply")
call_targets = []
for offset in range(0, len(code), 4):
  word = struct.unpack_from("<I", code, offset)[0]
  if word & 0xfc000000 == 0x94000000:
    displacement = word & 0x3ffffff
    if displacement & 0x2000000:
      displacement -= 0x4000000
    call_targets.append(text[3] + offset + displacement * 4)
assert multiply in call_targets
assert elf.symbol("terminate") in call_targets
# The acceptance-only termination body really calls the existing SVC bridge
# with operation 3 and records the distinct unexpected-return phase 99.
value, size, _, _ = elf.symbols["terminate"]
words = struct.unpack("<" + "I" * (size // 4),
    code[value - text[3]:value - text[3] + size])
assert 0xd2800060 in words  # mov x0, #SYSCALL_EXIT
assert any((w & 0xffe0001f) == 0xd2800000 and
           ((w >> 5) & 0xffff) == 99 for w in words)  # phase marker
assert elf.symbol("acceptance_call") in call_targets
assert not any(s[1] in (4, 9) for s in elf.sections)
for label in ("acceptance_control", "acceptance_store"):
  original = elf.symbols[label]
  for corrupt in ((original[0], 0, original[2], original[3]),
                  (elf.symbol("__app_text_end"), *original[1:])):
    elf.symbols[label] = corrupt
    try:
      acceptance_symbols(elf)
    except ValueError:
      pass
    else:
      raise AssertionError("invalid diagnostic symbol accepted: " + label)
  elf.symbols[label] = original
print("PASS: linked fault/SVC/return instructions, exact symbol sections, "
      "negative metadata validation and no retained relocations")
with tempfile.TemporaryDirectory(prefix="orgos-acceptance-") as temp:
  executable = str(Path(temp) / "workload")
  subprocess.run([os.environ.get("HOST_CC", "cc"), "-std=gnu17", "-O2",
                  "-Wall", "-Wextra", "-Werror", "-I" + str(ROOT / "src"),
                  str(ROOT / "tests/application_workload_host.c"),
                  "-idirafter", str(ROOT / "userspace/include"),
                  str(ROOT / "userspace/runtime/syscall.c"),
                  str(ROOT / "userspace/runtime/ipc.c"),
                  "-o", executable], check=True)
  subprocess.run([executable], check=True)
