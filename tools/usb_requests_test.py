#!/usr/bin/env python3
"""Production deferred USB mechanisms with modeled context/hardware edges."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

cc = shlex.split(os.environ.get("CC", "cc"))
flags = ["-std=gnu17", "-DORGOS_DEVELOPMENT=1", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
         "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
         "-idirafter", "src", "-idirafter", "userspace/include"]
flags += shlex.split(os.environ.get("USB_REQUEST_TEST_FLAGS", ""))
with tempfile.TemporaryDirectory(prefix="orgos-usb-requests-") as directory:
    executable = str(Path(directory) / "requests")
    subprocess.run(cc + flags + ["tools/usb_requests_test.c",
        "src/ipc_usb_requests.c", "src/instance_authority.c",
        "src/usb_hardware_authority.c", "src/memory_observation_authority.c",
        "src/usb_policy_authority.c", "src/midi_policy_authority.c",
        "src/system_authority.c",
        "userspace/runtime/observation.c", "userspace/runtime/usb_observation.c",
        "userspace/applications/console/usb_request_commands.c",
        "common/format.c", "-o", executable], check=True)
    subprocess.run([executable], check=True)
