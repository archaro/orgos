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
  binary = work / "terminal_test"
  subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-O2",
                  "-DAPPLICATION_ACCEPTANCE_DIAGNOSTICS=1",
                  "-DAPPLICATION_STARTUP_DIAGNOSTICS=0",
                  "-Wall", "-Wextra", "-Werror", "-iquote", str(root / "src"),
                  "-iquote", str(work), str(root / "tests/terminal_host.c"),
                  str(root / "src/format.c"), "-o", str(binary)], check=True)
  subprocess.run([str(binary)], check=True)
  # Compile the real application helper with the dispatcher/transport/copies.
  # This fixed native image descriptor does not depend on a target ELF.
  (work / "application.acceptance.h").write_text(
      (root / "tests/application_console_symbols.h").read_text())
  helper = work / "application_console_test"
  sources = ["tests/application_console_host.c",
             "src/application_console_diag.c",
             "src/application_diag_support.c", "src/el0_diag_support.c",
             "src/syscall.c", "src/ipc.c", "src/ipc_endpoints.c",
             "src/ipc_console.c", "src/user_memory.c", "src/format.c"]
  subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-O2",
                  "-DAPPLICATION_ACCEPTANCE_DIAGNOSTICS=1",
                  "-DAPPLICATION_STARTUP_DIAGNOSTICS=0",
                  "-Wall", "-Wextra", "-Werror", "-ffunction-sections",
                  "-fdata-sections", "-Wl,--gc-sections", "-iquote",
                  str(root / "src"), "-iquote", str(work),
                  *[str(root / s) for s in sources], "-o", str(helper)],
                 check=True)
  subprocess.run([str(helper)], check=True)
  generator = work / "midi_generate_test"
  subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-O2",
                  "-Wall", "-Wextra", "-Werror", "-iquote", str(root / "src"),
                  str(root / "tests/midi_generate_host.c"), "-o",
                  str(generator)], check=True)
  subprocess.run([str(generator)], check=True)
