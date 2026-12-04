#!/usr/bin/env python3
"""Exercise production exit dispatch/ownership with synthetic MMU and traps."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="orgos-exit-") as temporary:
  executable = str(Path(temporary) / "test")
  subprocess.run([os.environ.get("HOST_CC", "cc"), "-std=gnu17", "-O2",
                  "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined",
                  "-fno-sanitize-recover=all", "-ffunction-sections",
                  "-fdata-sections", "-Isrc", "tests/application_exit_host.c",
                  "src/el0_context_diag.c", "src/kernel_user_code.c",
                  "src/user_memory.c", "src/el0_diag_support.c",
                  "src/syscall.c", "-Wl,--gc-sections", "-o", executable],
                 cwd=ROOT, check=True)
  subprocess.run([executable], check=True)
