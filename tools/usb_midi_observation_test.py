#!/usr/bin/env python3
"""Fixed USB/MIDI observation fixtures; no target-hardware claims."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

cc = shlex.split(os.environ.get("CC", "cc"))
flags = ["-std=gnu17", "-DORGOS_DEVELOPMENT=1", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
         "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections", "-idirafter", "src"]
flags += shlex.split(os.environ.get("OBSERVATION_TEST_FLAGS", ""))
fixtures = {
    "history": ["tools/usb_history_test.c"],
    "service-fault": ["tools/usb_service_fault_test.c"],
    "lifecycle": ["tools/usb_lifecycle_test.c"],
    "hub-reset": ["tools/usb_hub_reset_test.c", "src/usb_hub.c"],
    "completion": ["tools/xhci_completion_test.c", "src/xhci_completion.c"],
    "xhci-commands": ["tools/xhci_command_async_test.c", "src/xhci_completion.c"],
    "xhci-controls": ["tools/xhci_control_async_test.c", "src/xhci_device.c",
        "src/xhci_completion.c"],
    "xhci-construction": ["tools/xhci_construction_test.c"],
    "xhci-owners": ["tools/xhci_owner_test.c", "src/xhci_device.c",
        "src/xhci_control.c", "src/xhci_bulk_in.c", "src/xhci_bulk_out.c",
        "src/xhci_completion.c"],
    "xhci-transfers": ["tools/xhci_transfer_owner_test.c", "src/xhci_device.c",
        "src/xhci_control.c", "src/xhci_bulk_in.c", "src/xhci_bulk_out.c",
        "src/xhci_hub.c", "src/xhci_completion.c"],
    "receiver": ["tools/usb_receiver_test.c", "src/usb_midi_rx.c",
                 "src/usb_midi.c"],
    "records": ["tools/usb_record_test.c"],
    "queues": ["tools/midi_observation_queue_test.c", "src/midi_usb_bridge.c",
               "src/midi_stream.c"],
    "protocol": ["tools/usb_midi_observation_test.c",
        "src/ipc_usb_observation.c", "src/ipc_midi_observation.c",
        "src/ipc_midi_policy.c", "src/application_authority.c", "src/instance_authority.c",
        "userspace/runtime/observation.c", "userspace/runtime/usb_observation.c",
        "userspace/runtime/usb.c",
        "userspace/runtime/midi_observation.c",
        "userspace/applications/console/usb_midi_commands.c",
        "userspace/applications/console/midi_commands.c",
        "userspace/applications/console/midi_common.c",
        "userspace/applications/console/midi_port_commands.c",
        "userspace/applications/console/midi_io_commands.c",
        "userspace/applications/console/midi_work.c", "userspace/runtime/time.c",
        "userspace/runtime/midi_io.c",
        "userspace/runtime/midi_ports.c",
        "userspace/applications/console/usb_request_commands.c", "common/format.c"]}
with tempfile.TemporaryDirectory(prefix="orgos-usb-midi-") as directory:
  for name, sources in fixtures.items():
    executable = str(Path(directory) / name)
    extra = (["-Wno-unused-parameter", "-Wno-misleading-indentation",
        "-idirafter", "userspace/include", "-idirafter",
        "obj/production/console-console/applications/console/include"] if name == "protocol" else [])
    subprocess.run(cc + flags + extra + sources + ["-o", executable], check=True)
    subprocess.run([executable], check=True,
        timeout=20 if name in {"xhci-commands", "xhci-controls"} else None)
