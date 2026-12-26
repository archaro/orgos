#!/usr/bin/env python3
"""Focused native memory service/client/presentation fixtures, no target claims."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

with tempfile.TemporaryDirectory(prefix="orgos-memory-") as directory:
  executable = str(Path(directory) / "memory-check")
  command = shlex.split(os.environ.get("CC", "cc")) + [
      "-std=gnu17", "-DORGOS_DEVELOPMENT=1", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
      "-idirafter", "userspace/include", "-idirafter",
      "obj/production/console-console/applications/console/include", "-idirafter", "src",
      "src/ipc_memory.c", "src/memory_information.c",
      "src/startup_observations.c", "src/memory_observation_authority.c",
      "src/instance_authority.c", "src/page.c", "userspace/runtime/memory.c",
      "src/development/foreground_timing.c",
      "userspace/applications/console/memory_commands.c",
      "common/format.c",
      "tools/memory_information_test.c", "-o", executable]
  subprocess.run(command, check=True)
  for case in [[], ["unavailable"], ["old"]]:
    subprocess.run([executable] + case, check=True)
