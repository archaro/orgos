#!/usr/bin/env python3
"""Focused native system-service fixture; no target-hardware claims."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

with tempfile.TemporaryDirectory(prefix="orgos-system-") as directory:
  executable = str(Path(directory) / "system-check")
  command = shlex.split(os.environ.get("CC", "cc")) + [
      "-std=gnu17", "-DORGOS_DEVELOPMENT=1", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
      "-fno-pie", "-no-pie", "-ffunction-sections", "-fdata-sections",
      "-Wl,--gc-sections", "-idirafter", "userspace/include",
      "-idirafter", "obj/console/userspace/include", "-idirafter", "src", "-idirafter", "obj/console/userspace",
      "src/ipc_system.c", "src/ipc_supervisor.c", "src/ipc_system_msi_policy.c", "src/system_information.c", "src/system_authority.c",
      "src/system_control.c", "src/instance_authority.c",
      "src/memory_observation_authority.c", "userspace/runtime/system.c",
      "userspace/runtime/memory.c", "common/format.c",
      "userspace/applications/console/commands.c",
      "userspace/applications/console/memory_commands.c",
      "userspace/applications/console/system_commands.c",
      "userspace/applications/console/usb_midi_commands.c",
        "userspace/applications/console/midi_commands.c",
        "userspace/applications/console/midi_common.c",
        "userspace/applications/console/midi_port_commands.c",
        "userspace/applications/console/midi_io_commands.c",
        "userspace/applications/console/midi_work.c",
        "userspace/runtime/midi_io.c",
        "userspace/runtime/midi_ports.c",
        "userspace/applications/console/usb_request_commands.c",
      "userspace/runtime/observation.c",
      "userspace/runtime/usb_observation.c",
      "userspace/runtime/midi_observation.c",
      "tools/system_information_test.c", "tools/system_ipc_diagnostic_test.c",
      "src/ipc.c", "src/ipc_endpoints.c", "src/ipc_echo.c",
      "src/ipc_usb.c", "src/usb_policy_authority.c",
      "src/user_memory.c", "src/development/el0_diag_support.c",
      "-Wl,--defsym,__el0_text_start=0x90000",
      "-Wl,--defsym,ipc_diag_trap=0x90100",
      "-Wl,--defsym,ipc_diag_after=0x90104",
      "-Wl,--defsym,syscall_diag_bad_fault=0x90200",
      "-Wl,--defsym,__image_phys_start=0x80000",
      "-Wl,--defsym,__image_phys_end=0x200000",
      "-Wl,--defsym,__stack_bottom=0x180000",
      "-Wl,--defsym,__stack_top=0x184000", "-o", executable]
  for development in [1, 0]:
    selected = [('-DORGOS_DEVELOPMENT='+str(development))
                if x == '-DORGOS_DEVELOPMENT=1' else x for x in command]
    subprocess.run(selected, check=True)
    for case in [[], ["unavailable"], ["unsupported"], ["maximum"], ["invalid-dma"]]:
      subprocess.run([executable] + case, check=True)

  irq = str(Path(directory) / "irq-check")
  subprocess.run(shlex.split(os.environ.get("CC", "cc")) + [
      "-std=gnu17", "-DORGOS_DEVELOPMENT=1", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
      "-Isrc", "src/irq.c", "tools/system_irq_test.c", "-o", irq], check=True)
  subprocess.run([irq], check=True)
