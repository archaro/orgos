#!/usr/bin/env python3
"""Production console wrappers with one observed, substituted IPC per call."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="orgos-console-api-") as directory:
  binary = Path(directory) / "console_api_test"
  subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-O2",
                  "-Wall", "-Wextra", "-Werror",
                  "-idirafter", str(root / "userspace/include"),
                  "-idirafter", str(root / "src"),
                  str(root / "tests/console_api_host.c"),
                  str(root / "userspace/runtime/console.c"),
                  "-o", str(binary)], check=True)
  subprocess.run([str(binary)], check=True)
