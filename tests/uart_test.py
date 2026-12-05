#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run production UART logic with native MMIO/IRQ/barrier substitutes.

Only platform includes and AArch64 barriers are replaced in a temporary
copy. No production test mode is compiled into firmware. This models
interleavings, not architectural ordering or physical interrupt delivery.
"""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/uart.c").read_text()
for header in ("mmio.h", "kernel_status.h"):
  include = f'#include "{header}"'
  assert source.count(include) == 1
  source = source.replace(include, "/* Native platform from harness. */")
for domain in ("ish", "sy"):
  barrier = f'__asm__ volatile("dmb {domain}" ::: "memory");'
  assert barrier in source
  source = source.replace(barrier, f'test_barrier("{domain}");')
assert "__asm__" not in source
with tempfile.TemporaryDirectory(prefix="orgos-uart-") as directory:
  work = Path(directory)
  (work / "uart_under_test.c").write_text(source)
  binary = work / "uart_test"
  subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-O2",
                  "-Wall", "-Wextra", "-Werror", "-iquote", str(root / "src"),
                  "-iquote", str(work), str(root / "tests/uart_host.c"),
                  "-o", str(binary)], check=True)
  subprocess.run([str(binary)], check=True)
