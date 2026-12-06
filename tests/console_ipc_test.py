#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Production endpoint/transport/copies with simulated UART and contexts."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/el0_context.c").read_text()
start = source.index("bool el0_context_foreground_quiescent(void) {")
end = source.index("\n}", start) + 2
with tempfile.TemporaryDirectory(prefix="orgos-console-ipc-") as directory:
  work = Path(directory)
  (work / "quiescence.c").write_text(source[start:end] + "\n")
  binary = work / "console_ipc_test"
  subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-O2",
                  "-DAPPLICATION_ACCEPTANCE_DIAGNOSTICS=0",
                  "-DAPPLICATION_STARTUP_DIAGNOSTICS=0",
                  "-Wall", "-Wextra", "-Werror", "-iquote", str(root / "src"),
                  "-iquote", str(work), str(root / "tests/console_ipc_host.c"),
                  "-idirafter", str(root / "userspace/include"),
                  "-idirafter", str(root / "src"),
                  str(root / "userspace/runtime/console.c"),
                  str(root / "src/format.c"), "-o", str(binary)], check=True)
  subprocess.run([str(binary)], check=True)
