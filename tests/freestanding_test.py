#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""AArch64 headers, independent support linkage and dependency boundaries."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from build_support import add_fixture, application_config, build_dir, kernel_dir, user_dir
from capacity_fixtures import ROOT, copy_source
sys.path.insert(0, str(ROOT / "tools"))
from user_image import Elf

HEADERS = ("stddef.h", "stdint.h", "stdbool.h", "limits.h", "string.h")
MEMORY = ("memset", "memcpy", "memmove", "memcmp")


def main():
  cross = os.environ.get("CROSS", "aarch64-linux-gnu-")
  env = dict(os.environ)
  for key in ("APP", "MAKEFLAGS", "MFLAGS"):
    env.pop(key, None)
  with tempfile.TemporaryDirectory(prefix="orgos-freestanding-") as temporary:
    work = Path(temporary)
    copy_source(work)

    def run(args, ok=True):
      result = subprocess.run(args, cwd=work, env=env, text=True,
                              capture_output=True)
      log = result.stdout + result.stderr
      assert (result.returncode == 0) == ok, log[-16000:]
      if ok:
        assert "warning:" not in log.lower(), log
      return log

    def make(*args, ok=True):
      return run(["make", "-j4", *args], ok)

    def compile_header(source, extra=(), ok=True):
      (work / "unit.c").write_text(source)
      run([cross + "gcc", "-std=gnu17", "-mcpu=cortex-a72", "-O2",
           "-ffreestanding", "-fno-builtin", "-fno-pie", "-fno-pic",
           "-mgeneral-regs-only", "-mstrict-align", "-mcmodel=small",
           "-nostdinc", "-Iuserspace/include", "-Wall", "-Wextra", "-Werror",
           "-MD", "-MP", *extra, "-c", "unit.c", "-o", "unit.o"], ok)
      if ok:
        rule = (work / "unit.d").read_text().replace("\\\n", " ").split("\n")[0]
        dependencies = {Path(p) for p in rule.split(":", 1)[1].split()}
        approved = {Path("unit.c")} | {
            Path("userspace/include") / name for name in HEADERS}
        assert dependencies <= approved, dependencies
        obj = Elf(work / "unit.o", 1)
        assert not any(section[2] & 2 and section[5]
                       for section in obj.sections), "Header emitted storage/code"

    for header in HEADERS:
      compile_header('#include <' + header + '>\n' +
                     '#include <' + header + '>\n')
    orders = [HEADERS[n:] + HEADERS[:n] for n in range(5)]
    orders += [tuple(reversed(HEADERS))]
    for order in orders:
      compile_header("".join('#include <' + h + '>\n' for h in order * 2))
    compile_header((ROOT / "tests/freestanding_abi.c").read_text())
    compile_header('#include <limits.h>\n'
                   '_Static_assert(CHAR_MIN == -128 && CHAR_MAX == 127, "char");\n',
                   ("-fsigned-char",))
    for header in HEADERS:
      path = work / "userspace/include" / header
      original = path.read_bytes()
      path.unlink()
      compile_header('#include <' + header + '>\n', ok=False)
      path.write_bytes(original)
    print("PASS: target ABI assertions, five standalone headers, six repeated "
          "orders, complete dependency closure and missing-header rejection")

    fixture = add_fixture(work)
    config = fixture / "application.mk"
    config.write_text(application_config("fixture", "fixture_entry", "none",
                                        ("entry.S", "support.c")).replace(
        "USER_RUNTIME_SOURCES :=", "USER_RUNTIME_SOURCES := common/memory.c"))
    (fixture / "entry.S").write_text(
        '.section .text.entry,"ax",%progbits\n.global fixture_entry\n'
        '.type fixture_entry,%function\nfixture_entry: bl support_run\n'
        'brk #0\n.size fixture_entry,.-fixture_entry\n'
        '.section .note.GNU-stack,"",%progbits\n')
    source = fixture / "support.c"
    original = '''#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <limits.h>
#include <string.h>
#include "fixture.h"
_Static_assert(sizeof(size_t) == 8 && _Alignof(max_align_t) == 16, "ABI");
static unsigned char first[UINT8_MAX + 2], second[UINT8_MAX + 2];
volatile int fixture_result;
unsigned long support_run(void) {
  memset(first, 0x1a, sizeof(first));
  memcpy(second, first, sizeof(first));
  memmove(second + 1, second, sizeof(second) - 1);
  bool equal = memcmp(first, second, sizeof(first)) == 0;
  fixture_result = equal;
  return (uintptr_t)second != (uintptr_t)NULL && equal;
}
'''
    source.write_text(original)
    normal_log = make("all", "userspace")
    fixture_log = make("APP=fixture", "all", "userspace")
    for line in (normal_log + fixture_log).splitlines():
      if " -c " in line:
        assert ("-fno-tree-loop-distribute-patterns" in line) == (
            "-c common/memory.c" in line), line
    user = work / user_dir("fixture")
    elf = Elf(user / "application.elf", 2)
    assert not any(name.startswith("acceptance_") for name in elf.symbols)
    assert not (user / "application.acceptance.h").exists()
    assert [p[1] for p in elf.segments] == [5, 4, 6]
    assert not any(s[1] in (4, 6, 9, 11) for s in elf.sections)
    text = elf.named[".text"]
    code = elf.contents(text)
    value, size, _, _ = elf.symbols["support_run"]
    targets = set()
    for pc in range(value, value + size, 4):
      word = int.from_bytes(code[pc - text[3]:pc - text[3] + 4], "little")
      if word & 0xfc000000 == 0x94000000:
        offset = word & 0x3ffffff
        if offset & 0x2000000:
          offset -= 0x4000000
        targets.add(pc + offset * 4)
    assert {elf.symbol(name) for name in MEMORY} <= targets
    for name in MEMORY:
      address, size, index, info = elf.symbols[name]
      assert info & 15 == 2 and size > 0 and elf.sections[index] == text
      assert text[3] <= address < text[3] + len(code) < 1 << 36

    def inspect_instructions(path):
      disassembly = run([cross + "objdump", "-d", str(path)])
      for line in disassembly.splitlines():
        fields = line.split("\t")
        if len(fields) < 3:
          continue
        mnemonic = fields[2].strip()
        operands = fields[3] if len(fields) > 3 else ""
        assert not mnemonic.startswith(("f", "ld1", "st1")), line
        branch = mnemonic in ("b", "bl", "br", "blr", "ret") or mnemonic.startswith("b.")
        if not branch:
          assert not re.search(r"\b(?:[vqdshb][0-9]+|v[0-9]+\.[0-9]+[bhsd])\b", operands), line
      return disassembly

    inspect_instructions(user / "application.elf")
    for path in (work / kernel_dir() / "common/memory.o",
                 user / "common/memory.o"):
      obj = Elf(path, 1)
      assert not run([cross + "nm", "-u", str(path)]).strip()
      instructions = inspect_instructions(path)
      assert not re.search(r"\tbl\s|\tblr\s", instructions), instructions
      assert sum(obj.symbols[n][1] for n in MEMORY) <= obj.named[".text"][5]
      print("PASS: memory object", path.relative_to(work),
            "text", obj.named[".text"][5], "bytes; no calls/helpers/FP/SIMD")
    for path in (work / kernel_dir() / "common/memory.su",
                 user / "common/memory.su"):
      rows = path.read_text().splitlines()
      assert len(rows) == 4 and all(row.split("\t")[1:] == ["0", "static"]
                                    for row in rows), rows
    stack = (user / "applications/fixture/support.su").read_text().strip()
    print("PASS: zero-byte memory frames in both objects; fixture stack:", stack)
    print("PASS: independently linked all-four-routine application, generic "
          "permissions and local call destinations; no target execution claimed")

    def stamps(app):
      return {p.relative_to(work / build_dir(app)): p.stat().st_mtime_ns
              for p in (work / build_dir(app)).rglob("*") if p.is_file()}

    normal = stamps("acceptance")
    old = (user / "applications/fixture/support.o").stat().st_mtime_ns
    for name in HEADERS:
      header = work / "userspace/include" / name
      contents = header.read_text()
      header.write_text(contents + "\n// Header dependency probe.\n")
      make("APP=fixture", "profile")
      now = (user / "applications/fixture/support.o").stat().st_mtime_ns
      assert now != old and stamps("acceptance") == normal
      old = now
      header.write_text(contents)
      make("APP=fixture", "profile")
    # Common-source edits update both independent objects in each profile.
    memory = work / "common/memory.c"
    memory.write_text(memory.read_text() + "\n// Shared source probe.\n")
    for app in ("fixture", "acceptance"):
      before = stamps(app)
      make("APP=" + app, "profile")
      after = stamps(app)
      for name in (Path("kernel/common/memory.o"),
                   Path("userspace/common/memory.o")):
        assert after[name] != before[name]
      if app == "fixture":
        assert stamps("acceptance") == normal
    print("PASS: every public header tracks actual consumers; common-source "
          "changes rebuild distinct kernel/userspace objects per selection")

    # Both private kernel headers and arbitrary external header paths reject.
    (work / "outside.h").write_text("#define OUTSIDE 1\n")
    for include, expected in (
        ('../../../src/el0_layout.h', "unapproved kernel header dependency"),
        ('../../../outside.h', "unapproved application dependency")):
      source.write_text(original + '\n#include "' + include + '"\n')
      retained = (work / "kernel8.img").read_bytes()
      log = make("APP=fixture", ok=False)
      assert expected in log and (work / "kernel8.img").read_bytes() == retained
      assert not (user / "application.bin").exists()
      source.write_text(original)
      make("APP=fixture", "profile")
    old = stamps("fixture")
    make("APP=fixture", "profile", "userspace")
    assert stamps("fixture") == old
    print("PASS: kernel/external dependencies reject, no failed publication, "
          "and unchanged support builds preserve timestamps")


if __name__ == "__main__":
  main()
