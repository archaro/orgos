#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Command tracking, complete immutable snapshots and claim audit boundaries."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from capacity_fixtures import ROOT, copy_source
from build_support import build_dir, user_dir


def main():
  cc = os.environ.get("HOST_CC", "cc")
  with tempfile.TemporaryDirectory(prefix="orgos-runtime-debt-") as temporary:
    work = Path(temporary)
    flags = [cc, "-std=gnu17", "-O2", "-Wall", "-Wextra", "-Werror",
             "-ffunction-sections", "-fdata-sections", "-Isrc"]
    shared = ["src/el0_context_diag.c", "src/kernel_user_code.c",
              "src/user_memory.c", "src/syscall.c", "src/el0_diag_support.c"]
    for pages in (2, 4):
      executable = str(work / "snapshot")
      subprocess.run([*flags, "-DFIXTURE_TEXT_BYTES=" + str(pages * 4096),
          "tests/application_diag_support_host.c", "src/application_diag_support.c",
          *shared, "-Wl,--gc-sections", "-o", executable], cwd=ROOT, check=True)
      subprocess.run([executable], check=True)
    executable = str(work / "service")
    subprocess.run([*flags, "tests/service_audit_host.c", *shared, "src/ipc.c",
        "src/ipc_echo.c", "src/ipc_endpoints.c", "-Wl,--gc-sections",
        "-o", executable], cwd=ROOT, check=True)
    subprocess.run([executable], check=True)

    copy_source(work)
    env = dict(os.environ)
    for name in ("APP", "MAKEFLAGS", "MFLAGS"):
      env.pop(name, None)

    def make(app, *args):
      r = subprocess.run(["make", "-j4", "APP=" + app, *args], cwd=work,
                         env=env, text=True, capture_output=True)
      log = r.stdout + r.stderr
      assert r.returncode == 0 and "warning:" not in log.lower(), log[-16000:]

    def stamp(path):
      return (work / path).stat().st_mtime_ns

    def snapshot(app):
      directory = work / build_dir(app)
      return {str(p.relative_to(directory)): (p.stat().st_mtime_ns, p.read_bytes())
              for p in directory.rglob("*") if p.is_file()}

    for app in ("acceptance", "runtime_test"):
      make(app, "profile")
    acceptance = snapshot("acceptance")
    source = work / "Makefile"
    original = source.read_text()
    user = user_dir("runtime_test")
    main = user / "applications/runtime_test/main.o"
    elf = user / "application.elf"
    kernel = build_dir("runtime_test") / "kernel8.elf"
    kernel_object = build_dir("runtime_test") / "kernel/main.o"
    old = {p: stamp(p) for p in (main, elf, kernel_object)}
    source.write_text(original.replace("-mcmodel=small -Wall -Wextra -O2 -nostdinc",
                                      "-mcmodel=small -Wall -Wextra -O0 -nostdinc"))
    make("runtime_test", "profile")
    assert stamp(main) != old[main] and stamp(elf) != old[elf]
    assert stamp(kernel_object) == old[kernel_object]
    assert snapshot("acceptance") == acceptance
    source.write_text(original)
    make("runtime_test", "profile")
    print("PASS: userspace flag changes rebuild objects/link, preserve kernel "
          "compilation and inactive selection, and restore without clean")

    old = {p: stamp(p) for p in (main, elf, kernel_object)}
    source.write_text(original.replace("  -O2 \\\n", "  -O1 \\\n", 1))
    make("runtime_test", "profile")
    assert stamp(kernel_object) != old[kernel_object]
    assert stamp(main) == old[main] and stamp(elf) == old[elf]
    source.write_text(original)
    make("runtime_test", "profile")
    old = {p: stamp(p) for p in (main, elf, kernel_object, kernel)}
    source.write_text(original.replace("LDFLAGS := -T $(KERNEL_SCRIPT)",
                                      "LDFLAGS := -T $(KERNEL_SCRIPT) --fatal-warnings"))
    make("runtime_test", "profile")
    assert stamp(kernel) != old[kernel]
    assert all(stamp(p) == old[p] for p in (main, elf, kernel_object))
    source.write_text(original)
    make("runtime_test", "profile")
    print("PASS: kernel compile/link flag tracking rebuilds only actual consumers")

    real_cc = shutil.which("aarch64-linux-gnu-gcc")
    wrapper = work / "compiler"
    wrapper.write_text('#!/bin/sh\nexec "' + real_cc + '" "$@"\n')
    wrapper.chmod(0o755)
    make("runtime_test", "profile", "CC=" + str(wrapper))
    old = stamp(main)
    wrapper.write_text(wrapper.read_text() + "# New compiler executable identity.\n")
    make("runtime_test", "profile", "CC=" + str(wrapper))
    assert stamp(main) != old
    assert snapshot("acceptance") == acceptance
    make("runtime_test", "profile")
    before = snapshot("runtime_test")
    make("runtime_test", "profile", "userspace-check")
    assert snapshot("runtime_test") == before
    make("acceptance")
    assert snapshot("acceptance") == acceptance
    assert (work / "kernel8.img").read_bytes() == (
        work / build_dir("acceptance") / "kernel8.img").read_bytes()
    print("PASS: compiler identity changes rebuild, unchanged commands preserve "
          "timestamps and cached acceptance publishes correctly")


if __name__ == "__main__":
  main()
