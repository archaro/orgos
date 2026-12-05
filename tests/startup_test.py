#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Ordinary C startup: native mechanisms, target instructions and builds."""
import itertools
import json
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
from user_image import Elf, contract, inspect
from embedded_image_test import audit


def instructions(elf, name):
  value, size, index, info = elf.symbols[name]
  section = elf.sections[index]
  assert info & 15 == 2 and size % 4 == 0
  return list(struct.unpack("<" + "I" * (size // 4),
      elf.contents(section)[value - section[3]:value - section[3] + size]))


def calls(elf, name):
  start = elf.symbol(name)
  targets = []
  for n, word in enumerate(instructions(elf, name)):
    if word & 0xfc000000 == 0x94000000:
      delta = word & 0x3ffffff
      if delta & 0x2000000:
        delta -= 0x4000000
      targets.append(start + n * 4 + delta * 4)
  return targets


def startup(elf):
  assert elf.entry == elf.symbol("_start") == elf.symbol("__app_text_start")
  words = instructions(elf, "_start")
  assert len(words) == 3 and words[2] == 0xd4200000
  assert all(w & 0xfc000000 == 0x94000000 for w in words[:2])
  assert calls(elf, "_start") == [elf.symbol("main"), elf.symbol("orgos_exit")]
  # Only two BLs and BRK: no SP change, incoming LR use, init loops or return.
  assert 0x93407c01 in instructions(elf, "orgos_exit")  # sxtw x1,w0
  assert 0xd4207d00 in instructions(elf, "orgos_exit")  # defensive wrapper BRK
  assert 0xd65f03c0 not in instructions(elf, "orgos_exit")
  assert [p[1] for p in elf.segments] == [5, 4, 6]
  assert not any(s[1] in (4, 6, 9, 11) for s in elf.sections)
  assert not any(value >= 1 << 36 for value, size, index, info in
                 elf.symbols.values() if info & 15 in (1, 2))


def local_accesses(disassembly):
  helper = disassembly.split("<continued>:", 1)[1].split("\n\n", 1)[0]
  # Track the AAPCS64 pointer argument through register moves. Only the
  # input register is prescribed; saved-register allocation is not.
  aliases, loaded, stored = {0}, set(), set()
  for line in helper.splitlines():
    move = re.search(r"\bmov\s+x(\d+), x(\d+)\b", line)
    if move:
      destination, source = map(int, move.groups())
      if source in aliases:
        aliases.add(destination)
      else:
        aliases.discard(destination)
    if re.search(r"\bbl\s", line):
      aliases -= set(range(19))  # Caller-saved values expire at an ordinary call.
    access = re.search(r"\b(ldr|str)\s+w\d+, \[x(\d+)(?:,|\])", line)
    if access and int(access[2]) in aliases:
      (loaded if access[1] == "ldr" else stored).add(int(access[2]))
  assert loaded & stored, helper


def main():
  env = dict(os.environ)
  for name in ("APP", "MAKEFLAGS", "MFLAGS"):
    env.pop(name, None)
  with tempfile.TemporaryDirectory(prefix="orgos-startup-") as temporary:
    work = Path(temporary)
    copy_source(work)
    cc = os.environ.get("HOST_CC", "cc")
    native = [cc, "-std=gnu17", "-O2", "-Wall", "-Wextra", "-Werror"]
    executable = str(work / "native")
    memory = str(work / "memory.o")
    subprocess.run([*native, "-fno-builtin", "-fno-tree-loop-distribute-patterns",
                    *["-D" + name + "=orgos_" + name for name in
                      ("memset", "memcpy", "memmove", "memcmp")],
                    "-c", "common/memory.c", "-o", memory], cwd=work, check=True)
    subprocess.run([*native, "-fno-builtin", "-idirafter", "userspace/include",
                    "-Isrc", "tests/startup_workload_host.c", memory,
                    "userspace/runtime/syscall.c", "userspace/runtime/ipc.c",
                    "-o", executable],
                   cwd=work, check=True)
    subprocess.run([executable], check=True, timeout=20)
    subprocess.run([*native, "-ffunction-sections", "-fdata-sections", "-Isrc",
                    "-DAPPLICATION_ACCEPTANCE_DIAGNOSTICS=0",
                    "-DAPPLICATION_STARTUP_DIAGNOSTICS=1",
                    "tests/startup_runner_host.c", "src/application_diag_support.c",
                    "src/application_startup_diag.c", "src/el0_context_diag.c",
                    "src/kernel_user_code.c", "src/user_memory.c", "src/syscall.c",
                    "src/el0_diag_support.c", "src/ipc.c", "src/ipc_echo.c",
                    "src/ipc_endpoints.c", "-Wl,--gc-sections",
                    "-o", executable], cwd=work, check=True)
    subprocess.run([executable], check=True, timeout=20)

    def make(app, *args):
      r = subprocess.run(["make", "-j4", "APP=" + app, *args], cwd=work,
                         env=env, text=True, capture_output=True)
      log = r.stdout + r.stderr
      assert r.returncode == 0 and "warning:" not in log.lower(), log[-14000:]
      return log

    def snapshot(app):
      directory = work / build_dir(app)
      return {str(p.relative_to(directory)): (p.stat().st_mtime_ns, p.read_bytes())
              for p in directory.rglob("*") if p.is_file()}

    # Both selections start with no artifacts. Each independent full link.
    for app in ("acceptance", "runtime_test"):
      assert not (work / build_dir(app)).exists()
      make(app, "all", "userspace")
      make(app, "userspace-check")
      audit(work, app)
      before = snapshot(app)
      stamp = (work / "kernel8.img").stat().st_mtime_ns
      make(app, "all", "userspace")
      assert snapshot(app) == before
      assert (work / "kernel8.img").stat().st_mtime_ns == stamp
      kernel = (work / build_dir(app) / "kernel8.elf").read_bytes()
      if app == "acceptance":
        assert b"Application startup: UNAVAILABLE" in kernel
        assert b"Application runtime test:" in kernel
        elf = Elf(work / user_dir(app) / "application.elf", 2)
        assert "_start" not in elf.symbols and "main" not in elf.symbols
      else:
        assert b"Application startup test:" in kernel
        assert b"Application startup: UNAVAILABLE" not in kernel
        for label in ("runtime", "execution", "termination"):
          assert ("Application " + label + ": UNAVAILABLE").encode() in kernel
        assert b"Application admission generic " in kernel
        assert not (work / user_dir(app) / "application.acceptance.json").exists()
        assert not (work / user_dir(app) / "application.acceptance.h").exists()
        elf = Elf(work / user_dir(app) / "application.elf", 2)
        startup(elf)
        assert not any(n.startswith("acceptance_") for n in elf.symbols)
        assert {elf.symbol(n) for n in
                ("continued", "memory_check", "exchange", "orgos_nop",
                 "orgos_get_context_id", "orgos_exit")} <= set(calls(elf, "main"))
        assert calls(elf, "continued") == [elf.symbol("orgos_nop")]
        for name, minimum in (("memset", 2), ("memcpy", 4), ("memmove", 3),
                              ("memcmp", 6)):
          assert calls(elf, "memory_check").count(elf.symbol(name)) >= minimum
          # The independent production object supplies each linked body.
          memory_elf = Elf(work / user_dir(app) / "common/memory.o", 1)
          assert instructions(elf, name) == instructions(memory_elf, name)
        assert calls(elf, "exchange").count(elf.symbol("orgos_ipc_call")) == 4
        assert elf.symbols["request"][1] == 16
        assert elf.symbols["private"][1] == 24
        assert 0x128002c0 in instructions(elf, "main")  # mov w0,#-23
        print("PASS: actual linked calls to all four independent memory bodies, "
              "four IPC calls and negative main return; no target execution claimed")
        assert elf.symbols["initialised"][1] == elf.symbols["zero"][1] == 4
        disassembly = subprocess.check_output(["aarch64-linux-gnu-objdump", "-d",
            str(work / user_dir(app) / "application.elf")], text=True)
        for line in disassembly.splitlines():
          parts = line.split("\t")
          if len(parts) < 4 or parts[2] in ("b", "bl", "br", "blr", "ret") or parts[2].startswith("b."):
            continue
          assert not re.search(r"\b[vqdshb][0-9]+\b", parts[3]), line
        local_accesses(disassembly)
    print("PASS: clean builds, unchanged increments, trusted availability, "
          "ordinary target main/helper/local accesses, exact startup and EXIT")

    # A different legal register allocation must retain the same evidence.
    makefile = work / "Makefile"
    original_makefile = makefile.read_text()
    makefile.write_text(original_makefile +
                       "\nUSER_CFLAGS += -ffixed-x19 -ffixed-x20\n")
    make("runtime_test", "userspace")
    alternate = subprocess.check_output(["aarch64-linux-gnu-objdump", "-d",
        str(work / user_dir("runtime_test") / "application.elf")], text=True)
    local_accesses(alternate)
    makefile.write_text(original_makefile)
    make("runtime_test", "profile")
    print("PASS: C local-access evidence survives alternate saved-register allocation")

    retained = (work / "kernel8.img").read_bytes()
    for app in ("acceptance", "runtime_test"):
      shutil.rmtree(work / build_dir(app))
    processes = [subprocess.Popen(["make", "-j2", "APP=" + app, "profile"],
        cwd=work, env=env, text=True, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT) for app in ("acceptance", "runtime_test")]
    for process in processes:
      log = process.communicate()[0]
      assert process.returncode == 0 and "warning:" not in log.lower(), log[-14000:]
    assert (work / "kernel8.img").read_bytes() == retained
    for app in ("acceptance", "runtime_test", "acceptance", "runtime_test"):
      before = {a: snapshot(a) for a in ("acceptance", "runtime_test")}
      make(app)
      assert (work / "kernel8.img").read_bytes() == (work / build_dir(app) / "kernel8.img").read_bytes()
      assert all(snapshot(a) == before[a] for a in before)
      identity = (work / user_dir(app) / "application.identity.h").read_text()
      assert '"' + app + '"' in identity
    print("PASS: parallel isolated profile builds, cached switches both ways "
          "and correct selected firmware/identity publication")

    acceptance = snapshot("acceptance")
    source = work / "userspace/runtime/start.S"
    original = source.read_text()
    stamp = (work / user_dir("runtime_test") / "runtime/start.S.o").stat().st_mtime_ns
    source.write_text(original + "\n// Startup dependency probe.\n")
    make("acceptance", "profile")
    assert snapshot("acceptance") == acceptance
    make("runtime_test", "profile")
    assert snapshot("acceptance") == acceptance
    assert (work / user_dir("runtime_test") / "runtime/start.S.o").stat().st_mtime_ns != stamp
    source.write_text(original)
    make("runtime_test", "profile")
    print("PASS: reusable startup invalidates its actual consumer only")

    source = work / "userspace/applications/runtime_test/main.c"
    original = source.read_text()
    out = work / user_dir("runtime_test")
    for constants, data, bss in itertools.product((0, 1), repeat=3):
      unit = ""
      expr = []
      if constants:
        unit += ("const unsigned long constant = 7;\n"
                 "__attribute__((noipa)) static unsigned long read_constant("
                 "const volatile unsigned long *p) {return *p;}\n")
        expr += ["read_constant(&constant)"]
      if data:
        unit += "volatile unsigned int initialised = 37;\n"
        expr += ["initialised"]
      if bss:
        unit += "volatile unsigned int zero;\n"
        expr += ["zero"]
      source.write_text(unit + "int main(void) {return " + " + ".join(expr or ["0"]) + ";}\n")
      make("runtime_test", "userspace", str(user_dir("runtime_test") / "application.image.inc"))
      elf = Elf(out / "application.elf", 2)
      startup(elf)
      payload, metadata = inspect(elf, contract(out / "application.ld"), "_start")
      assert metadata == json.loads((out / "application.json").read_text())
      regions = metadata["regions"]
      assert regions["rodata"]["end"] - regions["rodata"]["start"] == constants * 8
      assert regions["rodata"]["file_size"] == 4096
      assert regions["data"]["file_size"] == data * 4
      assert regions["bss"]["end"] - regions["bss"]["start"] == bss * 4
      assert elf.segments[2][5:7] == (data * 4, 4096)
      assert len(payload) == 8192 + data * 4
    print("PASS: all 8 ordinary-startup empty constants/data/BSS combinations, "
          "zero template, actual entry/content, minimum immutable/full private pages")

    # Actual target returned W0 encodings, independently linked disposable C.
    for status in (0, 1, -1, -17, -2147483648, 2147483647):
      source.write_text("int main(void) {return " + str(status) + ";}\n")
      make("runtime_test", "userspace")
      elf = Elf(out / "application.elf", 2)
      startup(elf)
      words = instructions(elf, "main")
      assert words[-1] == 0xd65f03c0
      value = 0
      for word in words[:-1]:
        op = word & 0xff80001f
        immediate = ((word >> 5) & 0xffff) << (((word >> 21) & 3) * 16)
        if op == 0x12800000:  # MOVN W0
          value = ~immediate & 0xffffffff
        elif op == 0x52800000:  # MOVZ W0
          value = immediate
        elif op == 0x72800000:  # MOVK W0
          shift = ((word >> 21) & 3) * 16
          value = value & ~(0xffff << shift) | immediate
        else:
          raise AssertionError(hex(word))
      assert value == status & 0xffffffff
      # Wrapper SXTW reads W0, irrespective of unspecified upper X0 bits.
      for upper in (0, 0x12345678, 0xffffffff):
        x0 = upper << 32 | value
        signed = (x0 & 0x7fffffff) - (x0 & 0x80000000)
        assert signed == status
    source.write_text(original)
    make("runtime_test", "profile")
    make("acceptance")
    assert snapshot("acceptance") == acceptance
    print("PASS: six target main-return encodings including negative/extrema, "
          "W0 sign extension independent of X0 upper bits; final acceptance")


if __name__ == "__main__":
  main()
