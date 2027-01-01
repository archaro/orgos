#!/usr/bin/env python3
"""Focused current-functionality checks; hardware edges are modeled."""
import argparse
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
os.chdir(ROOT)
from images import prepare, boot_symbols
from fdt import check as check_fdt


def run(command):
    result = subprocess.run(command, text=True, capture_output=True)
    if result.returncode:
        sys.stderr.write("Failed: " + shlex.join(command) + "\n")
        sys.stderr.write(result.stdout + result.stderr)
        raise SystemExit(result.returncode)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("groups", nargs="*", metavar="GROUP")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    groups = args.groups or ["memory", "processes", "usb", "midi", "console"]
    if set(groups) - {"memory", "processes", "usb", "midi", "console"}:
        parser.error("groups: memory, processes, usb, midi, console")
    cc = shlex.split(os.environ.get("HOST_CC", "cc"))
    flags = ["-std=gnu17", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
             "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
             "-fno-pie", "-no-pie", "-Wno-misleading-indentation",
             "-DORGOS_DEVELOPMENT=1", "-Itests", "-idirafter", "src",
             "-idirafter", "userspace/include"]
    if args.sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        os.environ.setdefault("ASAN_OPTIONS", "detect_leaks=0:halt_on_error=1")
        os.environ.setdefault("UBSAN_OPTIONS", "halt_on_error=1:print_stacktrace=1")
    with tempfile.TemporaryDirectory(prefix="orgos-tests-") as temporary:
        work = Path(temporary)

        def compile_test(name, sources, extra=()):
            executable = work / (name + ".test")
            run(cc + flags + list(extra) + sources + ["-o", str(executable)])
            return executable

        def native(name, sources, extra=()):
            executable = compile_test(name, sources, extra)
            run([str(executable)])
            print(name + " PASS", flush=True)

        image = prepare(work) if {"memory", "processes"} & set(groups) else None
        if "memory" in groups:
            executable = compile_test("fdt", ["tests/fdt_test.c"])
            check_fdt(executable, work)
            executable = compile_test("mmu-boot", ["tests/mmu_boot_test.c",
                "src/application_image.c", "src/user_space_factory.c",
                "src/page.c", "src/kernel_map.c", "src/mmu_tables.c",
                "src/kernel_roots.c", "src/kernel_address.c", image],
                ["-UORGOS_DEVELOPMENT", "-DORGOS_DEVELOPMENT=0",
                 "-mcmodel=large", "-I" + str(work),
                 "-Wl,--wrap=kernel_pointer_physical",
                 "-Wl,--wrap=kernel_ram_pointer",
                 "-Wl,--wrap=kernel_roots_users_valid", *boot_symbols()])
            for case in [[], ["bad-idle"], ["bad-bootstrap"], ["empty-registry"]]:
                run([str(executable), *case])
            print("MMU initialization and publication guards PASS", flush=True)
        if "processes" in groups:
            process_sources = ["src/application_image.c", "src/kernel_map.c",
                "src/user_space_factory.c", "src/page.c", "src/el0_stack.c",
                "src/mmu_tables.c", "src/kernel_user_code.c", "src/el0_context.c",
                "src/user_memory.c", "src/execution_watchdog.c",
                "src/instance_resources.c", "src/midi_resources.c",
                "src/instance_authority.c", "src/application_authority.c",
                "src/terminal.c", "src/usb_hardware_authority.c",
                "src/usb_requests.c", "src/system_authority.c",
                "src/kernel_roots.c", "src/user_space_probe.c", image]
            process_flags = ["-UORGOS_DEVELOPMENT", "-DORGOS_DEVELOPMENT=0", "-mcmodel=large",
                "-I" + str(work), "-Wl,--defsym,__image_phys_end=0x2fc000",
                "-Wl,--defsym,__text_start=0xffffff8000081000",
                "-Wl,--defsym,__text_end=0xffffff8000090000",
                "-Wl,--defsym,__stack_bottom=0xffffff80002f8000",
                "-Wl,--defsym,__stack_top=0xffffff80002fc000"]
            native("processes", ["tests/processes_test.c", *process_sources,
                "src/ipc_process.c", "userspace/runtime/system.c",
                "userspace/runtime/observation.c",
                "userspace/applications/console/system_commands.c",
                "common/format.c"], process_flags +
                ["-Wl,--wrap=user_space_attach", "-Wl,--wrap=page_free_run"])
            supervisor = compile_test("console-admission",
                ["tests/console_admission_test.c", *process_sources,
                 "src/console_session.c", "src/scheduler.c", "src/syscall.c",
                 "common/format.c"], process_flags)
            for case in ["success", "sleep", "handover", "late-handover", "launch-failure", "resume-failure",
                         "short-loop", "unexpected-loop", "cleanup-timeout",
                         *("occupied-" + str(n) for n in range(8)),
                         *("revoked-" + str(n) for n in range(6))]:
                run([str(supervisor), case])
            print("Console staged admission and actual grant-owner validation PASS", flush=True)
            for capacity in (4, 1):
                native("scheduler-capacity-" + str(capacity),
                    ["tests/scheduler_test.c", *process_sources,
                     "src/scheduler.c", "src/syscall.c"],
                    process_flags + ["-DPROCESS_CAPACITY=" + str(capacity)])
            native("execution-policy", ["tests/execution_policy_test.c", *process_sources,
                "src/scheduler.c", "src/syscall.c"], process_flags)
            native("sleep", ["tests/sleep_test.c", *process_sources,
                "src/scheduler.c", "src/syscall.c", "src/ipc_process.c",
                "userspace/runtime/system.c", "userspace/runtime/observation.c"], process_flags)
            native("launch-workloads", ["tests/launch_workloads_test.c", *process_sources,
                "src/development/foreground_timing.c"],
                process_flags + ["-UORGOS_DEVELOPMENT", "-DORGOS_DEVELOPMENT=1",
                    "-Wl,--defsym,execution_watchdog_spin=0x90000",
                    "-Wl,--defsym,syscall_diag_bad_fault=0x90004",
                    "-Wl,--defsym,console_completion_fixture=0x90008",
                    "-Wl,--defsym,el0_arch_thread=0x9000c",
                    "-Wl,--defsym,el0_arch_faults=0x90010",
                    "-Wl,--defsym,execution_preemption_compute=0x90014",
                    "-Wl,--defsym,execution_sleep_program=0x90018"])
        if "usb" in groups:
            for name, sources in {
                "xhci-command": ["tests/xhci_command_async_test.c",
                                 "src/xhci_completion.c"],
                "xhci-control": ["tests/xhci_control_async_test.c",
                    "src/xhci_device.c", "src/xhci_completion.c"],
                "xhci-transfer": ["tests/xhci_transfer_owner_test.c",
                    "src/xhci_device.c", "src/xhci_control.c",
                    "src/xhci_bulk_in.c", "src/xhci_bulk_out.c",
                    "src/xhci_hub.c", "src/xhci_completion.c"],
                "usb-lifecycle": ["tests/usb_lifecycle_test.c"],
                "hub-reset": ["tests/usb_hub_reset_test.c", "src/usb_hub.c"],
                "usb-requests": ["tests/usb_requests_test.c",
                    "src/ipc_usb_requests.c", "src/instance_authority.c",
                    "src/usb_hardware_authority.c", "src/application_authority.c",
                    "src/system_authority.c", "userspace/runtime/observation.c",
                    "userspace/runtime/usb_observation.c",
                    "userspace/applications/console/usb_request_commands.c",
                    "common/format.c"],
            }.items():
                native(name, sources)
        if "midi" in groups:
            common = ["src/ipc_midi_ports.c", "src/ipc_midi_io.c",
                "src/midi_ports_usb.c", "src/usb_midi.c", "src/midi_usb_bridge.c",
                "src/midi_stream.c", "src/instance_authority.c",
                "src/application_authority.c", "src/usb_hardware_authority.c",
                "src/usb_requests.c", "src/system_authority.c",
                "userspace/runtime/midi_ports.c", "userspace/runtime/observation.c",
                "userspace/runtime/time.c", "userspace/runtime/midi_io.c",
                "common/format.c"]
            commands = ["userspace/applications/console/" + name + ".c"
                        for name in ["midi_commands", "midi_common",
                                     "midi_port_commands", "midi_io_commands"]]
            native("midi-resources", ["tests/midi_resources_test.c", *common,
                *commands, "src/midi_output.c",
                "userspace/applications/console/midi_work.c"])
            native("midi-io", ["tests/midi_io_test.c", *common, *commands,
                "src/ipc.c", "src/ipc_endpoints.c",
                "userspace/applications/console/midi_work.c"])
            native("midi-work", ["tests/midi_work_test.c", *common, *commands,
                "src/ipc_time.c", "userspace/runtime/console.c"])
        if "console" in groups:
            native("console", ["tests/console_restart_test.c",
                               "userspace/applications/console/editor.c"])
    print("Host tests PASS: " + ", ".join(groups), flush=True)


if __name__ == "__main__":
    main()
