#!/usr/bin/env python3
"""Focused policy/owner fixtures. No target hardware or EL0 execution claim."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

cc = shlex.split(os.environ.get("CC", "cc"))
flags = ["-std=gnu17", "-DORGOS_DEVELOPMENT=1", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
         "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
         "-idirafter", "src"]
flags += shlex.split(os.environ.get("POLICY_TEST_FLAGS", ""))
with tempfile.TemporaryDirectory(prefix="orgos-policy-") as directory:
  for name, sources in {
      "msi-owner": ["tools/msi_policy_owner_test.c", "src/usb_lifecycle.c"],
      "automatic-owner": ["tools/automatic_policy_owner_test.c"],
      "policy": ["tools/policy_test.c", "src/ipc_usb.c", "src/ipc_midi_policy.c",
        "src/ipc_system_msi_policy.c", "src/instance_authority.c",
        "src/usb_policy_authority.c", "src/usb_hardware_authority.c", "src/midi_provision_authority.c", "src/usb_requests.c", "src/midi_policy_authority.c",
        "src/system_authority.c", "src/memory_observation_authority.c",
        "userspace/runtime/system.c", "userspace/runtime/usb.c",
        "userspace/runtime/usb_observation.c", "userspace/runtime/midi_observation.c",
        "userspace/runtime/observation.c", "common/format.c",
        "userspace/applications/console/usb_midi_commands.c",
        "userspace/applications/console/midi_commands.c",
        "userspace/applications/console/midi_common.c",
        "userspace/applications/console/midi_port_commands.c",
        "userspace/applications/console/midi_io_commands.c",
        "userspace/applications/console/midi_work.c", "userspace/runtime/time.c",
        "userspace/runtime/midi_io.c",
        "userspace/runtime/midi_ports.c",
        "userspace/applications/console/usb_request_commands.c",
        "userspace/applications/console/system_commands.c"]}.items():
    executable = str(Path(directory) / name)
    subprocess.run(cc + flags + ["-Wno-misleading-indentation",
        "-idirafter", "userspace/include", "-idirafter",
        "obj/production/console-console/applications/console/include", "-idirafter",
        "obj/production/console-console/applications/console"] + sources + ["-o", executable], check=True)
    subprocess.run([executable], check=True)
