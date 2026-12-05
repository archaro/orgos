#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Production wrapper encoding, AArch64 instruction/ABI and dependency checks."""
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from build_support import build_dir, user_dir
from capacity_fixtures import ROOT, copy_source
sys.path.insert(0, str(ROOT / "tools"))
from user_image import Elf


def main():
  with tempfile.TemporaryDirectory(prefix="orgos-runtime-") as temporary:
    work = Path(temporary)
    abi = work / "abi"
    abi.mkdir()
    for name in ("syscall_abi.h", "ipc_abi.h"):
      shutil.copyfile(ROOT / "src" / name, abi / name)
    flags = ["-std=gnu17", "-O2", "-Wall", "-Wextra", "-Werror",
             "-fno-builtin", "-idirafter", str(ROOT / "userspace/include"),
             "-I" + str(abi)]
    for source in ("runtime_host.c", "runtime_workload_host.c"):
      executable = str(work / source[:-2])
      subprocess.run([os.environ.get("HOST_CC", "cc"), *flags,
                      str(ROOT / "tests" / source),
                      str(ROOT / "userspace/runtime/syscall.c"),
                      str(ROOT / "userspace/runtime/ipc.c"), "-o", executable],
                     check=True)
      subprocess.run([executable], check=True, timeout=20)

  # Actual target ELF, produced by normal independent application linking.
  elf = Elf(ROOT / user_dir() / "application.elf", 2)
  text = elf.named[".text"]
  contents = elf.contents(text)

  def code(name):
    value, size, index, info = elf.symbols[name]
    assert info & 15 == 2 and elf.sections[index] == text and size % 4 == 0
    data = contents[value - text[3]:value - text[3] + size]
    return list(struct.unpack("<" + "I" * (size // 4), data))

  bridge = code("orgos_syscall_raw")
  assert bridge == [0xaa0003e8, 0xaa0103e0, 0xaa0203e1, 0xaa0303e2,
                    0xaa0403e3, 0xaa0503e4, 0xaa0603e5,
                    0xd4000001, 0xd65f03c0], bridge
  assert elf.symbol("orgos_syscall_resume") == elf.symbol("orgos_syscall_raw") + 32
  assert code("orgos_syscall_resume") == [0xd65f03c0]
  def targets(name):
    start = elf.symbol(name)
    result = set()
    for n, word in enumerate(code(name)):
      if word & 0xfc000000 == 0x94000000:
        delta = word & 0x3ffffff
        if delta & 0x2000000:
          delta -= 0x4000000
        result.add(start + n * 4 + delta * 4)
    return result

  for name in ("orgos_nop", "orgos_get_context_id", "orgos_ipc_call", "orgos_exit"):
    assert elf.symbol("orgos_syscall_raw") in targets(name)
  for name in ("orgos_get_context_id", "orgos_ipc_call"):
    assert 0xf100001f in code(name)  # cmp x0,#0: full-width signed status.
    assert 0x9a9f0021 in code(name)  # csel x1,x1,xzr,eq: result in x1.
  wrapper_calls = targets("wrappers")
  assert {elf.symbol(n) for n in ("orgos_nop", "orgos_get_context_id",
                                 "orgos_ipc_call", "orgos_exit")} <= wrapper_calls
  assert elf.symbol("acceptance_call") not in wrapper_calls
  # Exact moves/ret touch only x0..x5/x8: no SP/LR or callee-saved writes.
  # Existing raw diagnostic bridge and named instruction sites are retained.
  assert code("acceptance_call")[:9] == bridge
  exit_code = code("orgos_exit")
  assert 0x93407c01 in exit_code  # sxtw x1,w0: canonical signed-32 argument.
  assert 0xd4207d00 in exit_code  # brk #0x3e8 after returned EXIT.
  assert not any(w == 0xd65f03c0 for w in exit_code)
  assert not any(s[1] in (4, 6, 9, 11) for s in elf.sections)
  assert [p[1] for p in elf.segments] == [5, 4, 6]
  assert not any(value >= 1 << 36 for value, size, index, info in
                 elf.symbols.values() if info & 15 in (1, 2))
  print("PASS: exact target bridge moves/SVC/ret, signed EXIT extension and "
        "defensive BRK, retained raw acceptance bridge and independent ELF")

  with tempfile.TemporaryDirectory(prefix="orgos-runtime-build-") as temporary:
    work = Path(temporary)
    copy_source(work)
    env = dict(os.environ)
    for name in ("APP", "MAKEFLAGS", "MFLAGS"):
      env.pop(name, None)

    def make(*args, ok=True):
      r = subprocess.run(["make", "-j4", *args], cwd=work, env=env,
                         text=True, capture_output=True)
      log = r.stdout + r.stderr
      assert (r.returncode == 0) == ok, log[-14000:]
      if ok:
        assert "warning:" not in log.lower(), log
      return log

    make("all", "userspace")
    user = work / user_dir()
    # Public/internal headers independently compile, repeat and reorder.
    headers = ("orgos/runtime.h", "orgos/syscall.h", "orgos/ipc.h")
    units = [(h,) for h in headers] + [headers * 2, tuple(reversed(headers))]
    for order in units:
      unit = "".join("#include <" + h + ">\n" for h in order)
      (work / "probe.c").write_text(unit + '''
_Static_assert(sizeof(int) == 4 && sizeof(long) == 8, "LP64");
''')
      subprocess.run(["aarch64-linux-gnu-gcc", "-std=gnu17", "-ffreestanding",
                      "-nostdinc", "-mgeneral-regs-only", "-Wall", "-Wextra",
                      "-Werror", "-Iuserspace/include", "-I" + str(user / "include"),
                      "-c", "probe.c", "-o", "probe.o"], cwd=work, check=True)
    (work / "probe.c").write_text('''#include "userspace/runtime/internal.h"
#include <orgos/syscall.h>
#include <orgos/ipc.h>
_Static_assert(sizeof(orgos_context_result_t) == 16 &&
    offsetof(orgos_context_result_t, context_id) == 8, "context return");
_Static_assert(sizeof(orgos_ipc_result_t) == 16 &&
    offsetof(orgos_ipc_result_t, length) == 8, "IPC return");
_Static_assert(_Alignof(orgos_context_result_t) == 8 &&
    _Alignof(orgos_ipc_result_t) == 8, "aggregate alignment");
''')
    subprocess.run(["aarch64-linux-gnu-gcc", "-std=gnu17", "-ffreestanding",
                    "-nostdinc", "-mgeneral-regs-only", "-Wall", "-Wextra",
                    "-Werror", "-Iuserspace/include", "-I" + str(user / "include"),
                    "-c", "probe.c", "-o", "probe.o"], cwd=work, check=True)
    (work / "probe.c").write_text(
        '#include <orgos/syscall.h>\n#include <orgos/ipc.h>\n'
        'void *not_public = (void *)&orgos_syscall_raw;\n')
    hidden = subprocess.run(["aarch64-linux-gnu-gcc", "-std=gnu17", "-nostdinc",
                             "-Iuserspace/include", "-I" + str(user / "include"),
                             "-c", "probe.c", "-o", "probe.o"], cwd=work,
                            text=True, capture_output=True)
    assert hidden.returncode != 0 and "orgos_syscall_raw" in hidden.stderr
    for path in ("userspace/include/orgos/runtime.h",
                 "userspace/include/orgos/syscall.h", "userspace/include/orgos/ipc.h",
                 "userspace/runtime/internal.h"):
      original = (work / path).read_text()
      (work / path).write_text(original + "\n// Runtime dependency probe.\n")
      before = {name: (user / "runtime" / name).stat().st_mtime_ns
                for name in ("syscall.o", "ipc.o")}
      make("all", "userspace")
      expected = ("syscall.o", "ipc.o") if path.endswith(("runtime.h", "internal.h")) else (
          "ipc.o",) if path.endswith("ipc.h") else ("syscall.o",)
      for name in expected:
        assert (user / "runtime" / name).stat().st_mtime_ns != before[name]
      (work / path).write_text(original)
      make("all", "userspace")
    source = work / "userspace/applications/acceptance/acceptance.c"
    original = source.read_text()
    source.write_text(original + '\n#include "../../runtime/internal.h"\n')
    retained = (work / "kernel8.img").read_bytes()
    log = make("all", ok=False)
    assert "unapproved application dependency" in log
    assert (work / "kernel8.img").read_bytes() == retained
    source.write_text(original)
    make("all", "userspace")
    disassembly = subprocess.check_output([
        "aarch64-linux-gnu-objdump", "-d", str(user / "application.elf")], text=True)
    # Register spellings in actual instruction operands, not hex branch targets.
    for line in disassembly.splitlines():
      parts = line.split("\t")
      if len(parts) < 4:
        continue
      op, operands = parts[2], parts[3]
      if op in ("b", "bl", "br", "blr", "ret") or op.startswith("b."):
        continue
      assert not re.search(r"\b[vqdshb][0-9]+\b", operands), line
    before = {p: p.stat().st_mtime_ns for p in (work / build_dir()).rglob("*")
              if p.is_file()}
    make("all", "userspace")
    assert all(p.stat().st_mtime_ns == stamp for p, stamp in before.items())
    print("PASS: public/internal target header layouts and inclusion, actual "
          "header dependencies, no FP/SIMD and unchanged runtime build")


if __name__ == "__main__":
  main()
