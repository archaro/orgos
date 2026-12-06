#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Native production ownership/editor tests with simulated UART/lifecycle.

No production test switches. The small structural quiescence predicate is
also taken verbatim from the context owner; other context calls are trusted
substitutes, not real EL0 transitions or physical fault/EXIT evidence.
"""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/el0_context.c").read_text()
start = source.index("bool el0_context_foreground_quiescent(void) {")
end = source.index("\n}", start) + 2
with tempfile.TemporaryDirectory(prefix="orgos-terminal-") as directory:
  work = Path(directory)
  (work / "quiescence.c").write_text(source[start:end] + "\n")
  oracle = (root / "src/application_console_diag.c").read_text()
  begin = oracle.index("static bool terminal_fault_expected(")
  finish = oracle.index("\n}", begin) + 2
  (work / "terminal_fault_oracle.c").write_text(oracle[begin:finish] + "\n")
  binary = work / "terminal_test"
  subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-O2",
                  "-DAPPLICATION_ACCEPTANCE_DIAGNOSTICS=1",
                  "-DAPPLICATION_STARTUP_DIAGNOSTICS=0",
                  "-Wall", "-Wextra", "-Werror", "-iquote", str(root / "src"),
                  "-iquote", str(work), str(root / "tests/terminal_host.c"),
                  str(root / "src/format.c"), "-o", str(binary)], check=True)
  subprocess.run([str(binary)], check=True)
