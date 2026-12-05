#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Execute the production memory bodies under native sanitizers."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="orgos-memory-") as temporary:
  work = Path(temporary)
  cc = os.environ.get("HOST_CC", "cc")
  flags = ["-std=gnu17", "-O2", "-Wall", "-Wextra", "-Werror",
           "-fno-builtin", "-fno-tree-loop-distribute-patterns",
           "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
           "-fno-pie", "-no-pie"]
  renames = ["-D" + name + "=orgos_" + name
             for name in ("memset", "memcpy", "memmove", "memcmp")]
  subprocess.run([cc, *flags, *renames, "-c", "common/memory.c",
                  "-o", str(work / "memory.o")], cwd=ROOT, check=True)
  undefined = subprocess.check_output(["nm", "-u", str(work / "memory.o")],
                                      text=True)
  names = {line.split()[-1] for line in undefined.splitlines()}
  assert not names.intersection(("memset", "memcpy", "memmove", "memcmp"))
  subprocess.run([cc, *flags, "tests/memory_host.c", str(work / "memory.o"),
                  "-o", str(work / "test")], cwd=ROOT, check=True)
  # This ptraced runner cannot run LeakSanitizer; these tests allocate no
  # dynamic storage. Address and undefined-behaviour checks remain enabled.
  env = dict(os.environ)
  env["ASAN_OPTIONS"] = env.get("ASAN_OPTIONS", "") + ":detect_leaks=0"
  subprocess.run([str(work / "test")], env=env, check=True)
