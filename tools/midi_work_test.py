#!/usr/bin/env python3
"""Fixed public-client application policy procedure; real native MIDI."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

flags = ["-std=gnu17", "-DORGOS_DEVELOPMENT=1", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
         "-Wno-misleading-indentation", "-ffunction-sections", "-fdata-sections",
         "-Wl,--gc-sections", "-idirafter", "src", "-idirafter", "userspace/include"]
flags += shlex.split(os.environ.get("MIDI_WORK_TEST_FLAGS", ""))
with tempfile.TemporaryDirectory(prefix="orgos-midi-work-") as directory:
    executable = str(Path(directory) / "resources")
    subprocess.run(shlex.split(os.environ.get("CC", "cc")) + flags + [
        "tools/midi_work_test.c", "src/ipc_time.c",
        "src/ipc_midi_ports.c", "src/ipc_midi_io.c",
        "src/midi_ports_usb.c",  "src/usb_midi.c",
        "src/midi_usb_bridge.c", "src/midi_stream.c",
        "src/instance_authority.c", "src/midi_provision_authority.c",
        "src/midi_policy_authority.c", "src/memory_observation_authority.c",
        "src/usb_hardware_authority.c", "src/usb_policy_authority.c",
        "src/usb_requests.c", "src/system_authority.c",
        "userspace/runtime/midi_ports.c", "userspace/runtime/observation.c",
        "userspace/applications/console/midi_commands.c",
        "userspace/applications/console/midi_common.c",
        "userspace/applications/console/midi_port_commands.c",
        "userspace/applications/console/midi_io_commands.c",
        "userspace/runtime/time.c", "userspace/runtime/console.c",
        "userspace/runtime/midi_io.c", "common/format.c",
        "-o", executable], check=True)
    subprocess.run([executable], check=True)
