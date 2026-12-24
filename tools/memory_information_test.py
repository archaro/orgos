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
      "obj/console/userspace/include", "-idirafter", "src",
      "src/ipc_memory.c", "src/memory_information.c",
      "src/startup_observations.c", "src/memory_observation_authority.c",
      "src/instance_authority.c", "src/page.c", "userspace/runtime/memory.c",
      "src/development/foreground_timing.c",
      "userspace/applications/console/commands.c",
      "userspace/applications/console/memory_commands.c",
      "userspace/applications/console/system_commands.c", "userspace/runtime/system.c", "common/format.c",
      "userspace/applications/console/usb_midi_commands.c",
        "userspace/applications/console/midi_commands.c",
        "userspace/applications/console/midi_common.c",
        "userspace/applications/console/midi_port_commands.c",
        "userspace/applications/console/midi_io_commands.c",
        "userspace/applications/console/midi_work.c",
        "userspace/runtime/midi_io.c",
        "userspace/runtime/midi_ports.c",
        "userspace/applications/console/usb_request_commands.c",
      "userspace/runtime/observation.c", "userspace/runtime/usb_observation.c",
      "userspace/runtime/midi_observation.c",
      "tools/memory_information_test.c", "-o", executable]
  subprocess.run(command, check=True)
  for case in [[], ["unavailable"], ["old"]]:
    subprocess.run([executable] + case, check=True)
