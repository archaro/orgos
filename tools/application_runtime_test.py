#!/usr/bin/env python3
"""Application images, mapping, lifetime, watchdog and supervision fixtures."""

import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from user_image import Elf, contract, embedding_sources, inspect


def run(command):
  subprocess.run(command, check=True)


def rejected(elf, layout):
  try:
    inspect(elf, layout, "_start")
  except ValueError:
    return
  raise AssertionError("malformed fixture accepted")


def main(ram_only=False):
  cross = os.environ.get("CROSS", "aarch64-linux-gnu-")
  cc = shlex.split(os.environ.get("CC", "cc"))
  cc += ["-DORGOS_DEVELOPMENT=1"]
  if ram_only:
    cc += shlex.split(os.environ.get("RAM_TEST_FLAGS", ""))
  with tempfile.TemporaryDirectory(prefix="orgos-capacity-") as directory:
    work = Path(directory)
    script = work / "application.ld"
    run([cross + "gcc", "-E", "-P", "-x", "c", "-include",
         "src/el0_layout.h", "-DAPPLICATION_ENTRY=_start",
         "userspace/application.ld.S", "-o", str(script)])
    layout = contract(script)
    page = layout["page_size"]

    def fixture(name, text, constants, data, bss, error=None):
      source = work / (name + ".S")
      source.write_text(
          '.section .text.entry,"ax"\n.global _start\n_start: ret\n' +
          ('.space ' + str(text - 4) + '\n' if text > 4 else '') +
          '.section .rodata,"a"\n.fill ' +
          str(constants) + ',1,0x35\n.section .data,"aw"\n.fill ' +
          str(data) + ',1,0x6d\n.section .bss,"aw",%nobits\n' +
          ('.space ' + str(bss) + '\n' if bss else '') +
          '.section .note.GNU-stack,"",%progbits\n')
      obj, elf = work / (name + ".o"), work / (name + ".elf")
      run([cross + "gcc", "-c", str(source), "-o", str(obj)])
      link = subprocess.run([cross + "ld", "-T", str(script),
          "--orphan-handling=error", "--build-id=none", "-z",
          "max-page-size=4096", str(obj), "-o", str(elf)],
          capture_output=True, text=True)
      if error:
        assert link.returncode and error in link.stderr, link.stderr
        return None
      assert link.returncode == 0, link.stderr
      image = Elf(elf, 2)
      payload, metadata = inspect(image, layout, "_start")
      binary = work / (name + ".bin")
      run([cross + "objcopy", "-O", "binary", str(elf), str(binary)])
      assert binary.read_bytes() == payload
      return image, payload, metadata

    text_cap = layout["text_end"] - layout["text_start"]
    const_cap = layout["rodata_end"] - layout["rodata_start"]
    data_cap = layout["data_end"] - layout["data_start"]
    image, payload, metadata = fixture("multi", page + 4, page + 23,
        2 * page + 37, page + 17)
    if not ram_only:
      fixture("full", text_cap, const_cap, data_cap, 0)
      fixture("text-over", text_cap + 4, 1, 0, 1,
              "Application text capacity")
      fixture("constants-over", 4, const_cap + 1, 0, 1,
              "Application constants capacity")
      fixture("data-over", 4, 1, data_cap + 1, 0,
              "Application data/BSS capacity")
      fixture("bss-over", 4, 1, 0, data_cap + 1,
              "Application data/BSS capacity")
      original = image.segments[2]
      image.segments[2] = original[:6] + (original[6] + page,) + original[7:]
      rejected(image, layout)
      image.segments[2] = original
      original = image.symbols["__app_bss_end"]
      image.symbols["__app_bss_end"] = (layout["data_end"] + 1,) + original[1:]
      rejected(image, layout)
      image.symbols["__app_bss_end"] = original
      original = image.raw
      padding = image.named[".rodata"][4] + page + 23
      image.raw = original[:padding] + b"\x01" + original[padding + 1:]
      rejected(image, layout)
      image.raw = original
      assert inspect(image, layout, "_start")[0] == payload

    # Link production C mechanisms against the checked temporary payload.
    # Host address/TTBR shims are confined to application_capacity_test.c.
    (work / "application.image.inc").write_text(
        embedding_sources(metadata, work)["application.image.inc"])
    (work / "application.bin").write_bytes(payload)
    backing = work / "backing.S"
    backing.write_text(
        '#include "el0_layout.h"\n.section .rodata\n.balign 4096\n'
        '.global __app_payload_start, __app_payload_end\n'
        '__app_payload_start:\n.incbin "' + str(work / "application.bin") +
        '"\n__app_payload_end:\n.section .bss\n.balign 4096\n' +
        ''.join('.global __app_data' + str(i) + '_start, __app_data' +
                str(i) + '_end\n__app_data' + str(i) + '_start:\n'
                '.skip EL0_APP_DATA_BYTES\n__app_data' + str(i) + '_end:\n'
                for i in range(2)) +
        ''.join('.global __el0_stack' + suffix + '_bottom, __el0_stack' +
                suffix + '_top\n__el0_stack' + suffix + '_bottom:\n'
                '.skip EL0_STACK_BYTES\n__el0_stack' + suffix + '_top:\n'
                for suffix in ('', '1')) +
        '.global __image_phys_end\n.set __image_phys_end, 0x307000\n'
        '.global __el0_text_start, __el0_text_end\n'
        '.set __el0_text_start, 0x90000\n.set __el0_text_end, 0x91000\n'
        '.global execution_watchdog_spin, syscall_diag_bad_fault, console_completion_fixture\n'
        '.set execution_watchdog_spin, 0x90000\n'
        '.set syscall_diag_bad_fault, 0x90004\n'
        '.set console_completion_fixture, 0x90008\n'
        '.section .note.GNU-stack,"",@progbits\n')
    executable = work / "capacity-check"
    capacity_command = cc + ["-std=gnu17", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
        "-ffunction-sections", "-fdata-sections", "-fno-pie", "-no-pie",
        "-Wl,--gc-sections", "-Isrc", "-I" + str(work),
        "src/application_image.c", "src/kernel_map.c", "tools/user_space_test.c", "src/el0_stack.c", "src/mmu_tables.c",
        "src/kernel_user_code.c", "src/el0_context.c", "src/user_memory.c",
        "src/execution_watchdog.c",
        "src/instance_resources.c", "src/midi_resources.c",
        "src/midi_provision_authority.c", "src/instance_authority.c",
        "src/terminal.c", "src/usb_policy_authority.c", "src/usb_hardware_authority.c", "src/usb_requests.c", "src/midi_policy_authority.c",
        "src/memory_observation_authority.c", "src/system_authority.c",
        "tools/kernel_ram_test.c" if ram_only else "tools/application_capacity_test.c",
        *(["src/page.c"] if ram_only else []), str(backing), "-o",
        str(executable)]
    run(capacity_command)
    run([str(executable)])
    if ram_only:
      return
    # Production retains the hierarchy but excludes diagnostic RX leaves.
    run(capacity_command + ["-UORGOS_DEVELOPMENT", "-DORGOS_DEVELOPMENT=0"])
    run([str(executable)])
    # Same checked payload and mapping setup, with modeled transitions/RX
    # boundaries to exercise actual lifetime and resource-owner code.
    (work / "application.identity.h").write_text(
        "#define EMBEDDED_APPLICATION_IS_CONSOLE 1\n")
    lifetime = work / "lifetime-check"
    run(cc + ["-std=gnu17", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
        "-ffunction-sections", "-fdata-sections", "-fno-pie", "-no-pie",
        "-Wl,--gc-sections", "-DINSTANCE_LIFETIME_TEST",
        "-Wl,--wrap=mmu_space_inspect",
        "-Wl,--defsym,__text_start=0x400000",
        "-Wl,--defsym,__text_end=0x800000",
        "-Wl,--defsym,__stack_bottom=0x180000",
        "-Wl,--defsym,__stack_top=0x184000",
        "-Wl,--defsym,exception_vectors=0x410000",
        "-Wl,--defsym,exception_irq_el1_observed=0x410004",
        "-Wl,--defsym,exception_irq_el0_observed=0x410008", "-Isrc",
        "-I" + str(work), "src/application_image.c", "src/kernel_map.c", "tools/user_space_test.c", "src/el0_stack.c",
        "src/mmu_tables.c", "src/kernel_user_code.c", "tools/process_context_test.c",
        "src/execution_watchdog.c", "src/kernel_status.c", "tools/serial_execution_test.c",
        "src/user_memory.c", "src/instance_resources.c", "src/midi_resources.c",
        "src/midi_provision_authority.c",
        "src/instance_authority.c", "src/terminal.c",
        "src/usb_policy_authority.c", "src/usb_hardware_authority.c", "src/usb_requests.c", "src/midi_policy_authority.c", "src/ipc_usb.c", "src/syscall.c", "src/development/foreground_timing.c",
        "src/ipc_midi_policy.c", "src/ipc_system_msi_policy.c",
        "src/memory_observation_authority.c", "src/system_authority.c",
        "src/ipc_console.c", "common/format.c", "tools/application_capacity_test.c", "tools/instance_lifetime_test.c",
        str(backing), "-o", str(lifetime)])
    run([str(lifetime)])
    native_lifetime = work / "midi-session-lifetime-check"
    run(cc + ["-DMIDI_NATIVE_LIFETIME"] + ["-std=gnu17", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
        "-ffunction-sections", "-fdata-sections", "-fno-pie", "-no-pie",
        "-Wl,--gc-sections", "-DINSTANCE_LIFETIME_TEST",
        "-Wl,--wrap=mmu_space_inspect",
        "-Wl,--defsym,__text_start=0x400000",
        "-Wl,--defsym,__text_end=0x800000",
        "-Wl,--defsym,__stack_bottom=0x180000",
        "-Wl,--defsym,__stack_top=0x184000",
        "-Wl,--defsym,exception_vectors=0x410000",
        "-Wl,--defsym,exception_irq_el1_observed=0x410004",
        "-Wl,--defsym,exception_irq_el0_observed=0x410008", "-Isrc",
        "-I" + str(work), "src/application_image.c", "src/kernel_map.c", "tools/user_space_test.c", "src/el0_stack.c",
        "src/mmu_tables.c", "src/kernel_user_code.c", "tools/process_context_test.c",
        "src/execution_watchdog.c", "src/kernel_status.c", "tools/serial_execution_test.c",
        "src/user_memory.c", "src/instance_resources.c", "src/midi_resources.c",
        "src/midi_provision_authority.c",
        "src/instance_authority.c", "src/terminal.c",
        "src/usb_policy_authority.c", "src/usb_hardware_authority.c", "src/usb_requests.c", "src/midi_policy_authority.c", "src/ipc_usb.c", "src/syscall.c", "src/development/foreground_timing.c",
        "src/ipc_midi_policy.c", "src/ipc_system_msi_policy.c",
        "src/memory_observation_authority.c", "src/system_authority.c",
        "src/ipc_console.c", "common/format.c", "tools/application_capacity_test.c", "tools/instance_lifetime_test.c",
        "tools/midi_native_lifetime.c", "src/midi_ports.c", "src/midi_port_io.c",
        "src/midi_input.c", "src/midi_usb_bridge.c", "src/midi_stream.c", "src/usb_midi.c",
        str(backing), "-o", str(native_lifetime)])
    run([str(native_lifetime)])
    print("Application capacity: linker/package bounds and padding PASS")


if __name__ == "__main__":
  main()
