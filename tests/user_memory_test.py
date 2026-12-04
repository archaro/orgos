#!/usr/bin/env python3
"""Run production copies/IPC under the synthetic context hardware fixture."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="orgos-user-memory-") as temporary:
  executable = str(Path(temporary) / "test")
  subprocess.run([os.environ.get("HOST_CC", "cc"), "-std=gnu17",
                  "-DAPPLICATION_ACCEPTANCE_DIAGNOSTICS=1", "-O2",
                  "-Wall", "-Wextra", "-Werror", "-DTEST_REAL_IPC",
                  "-ffunction-sections", "-fdata-sections", "-Isrc",
                  "tests/user_memory_host.c", "tests/ipc_buffer_diag_host.c",
                  "src/el0_context_diag.c",
                  "src/kernel_user_code.c", "src/user_memory.c",
                  "src/el0_diag_support.c",
                  "src/syscall.c", "src/ipc.c", "src/ipc_echo.c",
                  "src/ipc_endpoints.c", "-Wl,--gc-sections", "-o", executable],
                 cwd=ROOT, check=True)
  subprocess.run([executable], check=True)
