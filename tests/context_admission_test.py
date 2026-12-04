#!/usr/bin/env python3
"""Run actual C admission/policy code with synthetic hardware on the host."""

import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

with tempfile.TemporaryDirectory(prefix="orgos-admission-") as temporary:
  executable = str(Path(temporary) / "test")
  subprocess.run([os.environ.get("HOST_CC", "cc"), "-std=gnu17", "-O2",
                  "-Wall", "-Wextra", "-Werror", "-ffunction-sections",
                  "-fdata-sections", "-Isrc", "tests/context_admission_host.c",
                  "src/el0_context_diag.c", "src/kernel_user_code.c",
                  "src/user_memory.c", "src/syscall.c", "-Wl,--gc-sections",
                  "src/el0_diag_support.c",
                  "-o", executable], cwd=ROOT, check=True)
  subprocess.run([executable], check=True)
