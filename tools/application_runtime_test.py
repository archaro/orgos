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


def main(ram_only=False, boot_only=False):
  cross = os.environ.get("CROSS", "aarch64-linux-gnu-")
  cc = shlex.split(os.environ.get("CC", "cc"))
  cc += ["-DORGOS_DEVELOPMENT=1", "-UPROCESS_CAPACITY", "-DPROCESS_CAPACITY=2"]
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
    if not ram_only and not boot_only:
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
    # Native fixtures supply the CPU-pointer/PA and hardware boundaries.
    secondary, second_payload, second_metadata = fixture("second", page+4,
        page+23,2*page+37,page+17)
    # Distinct independently checked contents at the same canonical VAs.
    # Build a separate ELF, not a substituted descriptor or mutated payload.
    second_source=work/"second.S"
    second_source.write_text(second_source.read_text().replace('1,0x35','1,0x47').replace('1,0x6d','1,0x59'))
    run([cross+"gcc","-c",str(second_source),"-o",str(work/"second.o")])
    run([cross+"ld","-T",str(script),"--orphan-handling=error","--build-id=none",
         "-z","max-page-size=4096",str(work/"second.o"),"-o",str(work/"second.elf")])
    second_payload,second_metadata=inspect(Elf(work/"second.elf",2),layout,"_start")
    for name,contents,description in [("diagnostic",payload,metadata),
                                      ("console",second_payload,second_metadata)]:
      output=work/name;output.mkdir()
      (output/"application.bin").write_bytes(contents)
      (output/"application.image.inc").write_text(
          embedding_sources(description,output,name)["application.image.inc"])
    (work/"application.build.h").write_text(
        "#pragma once\n#define APPLICATION_BOOT_CONSOLE 1\n"
        "#define DEVELOPMENT_TEST_SELECTOR APPLICATION_DIAGNOSTIC\n"
        "#define APPLICATION_BUILD_COUNT 2U\n#define APPLICATION_BUILD_MASK 6U\n")
    entries=[]
    for name in ("diagnostic","console"):
      symbol="__application_"+name
      entries.append('  {.selector=APPLICATION_'+name.upper()+',.name="'+name+'",'
          '.payload_start='+symbol+'_start,.payload_end='+symbol+'_end,.image=\n'
          '#include "'+name+'/application.image.inc"\n},')
    (work/"application.catalogue.inc").write_text(
        'extern const unsigned char __application_diagnostic_start[],__application_diagnostic_end[];\n'
        'extern const unsigned char __application_console_start[],__application_console_end[];\n'
        'static const application_t catalogue[]={\n'+"\n".join(entries)+'\n};\n')
    backing = work / "backing.S"
    backing.write_text(
        '#include "el0_layout.h"\n.section .rodata\n.balign 4096\n'
        '.global __application_storage_start, __application_storage_end\n'
        '__application_storage_start:\n'+
        ''.join('.global __application_'+name+'_start, __application_'+name+'_end\n'
          '.balign 4096\n__application_'+name+'_start:\n.incbin "'+
          str(work/name/'application.bin')+'"\n__application_'+name+'_end:\n'
          for name in ('diagnostic','console'))+
        '__application_storage_end:\n'+
        '.global __image_phys_end\n.set __image_phys_end, 0x2fc000\n'
        '.global __el0_text_start, __el0_text_end\n'
        '.set __el0_text_start, 0x90000\n.set __el0_text_end, 0x91000\n'
        ''.join('.global el0_test_'+name+'\n.set el0_test_'+name+', '+hex(0x90010+4*n)+'\n'
            for n,name in enumerate(('check_resume', 'privileged', 'fault_resume', 'exit_resume', 'memory_begin_resume', 'read_done_resume', 'write_done_resume', 'exec_resume', 'kernel_read', 'kernel_read_resume', 'code_write', 'code_write_resume')))+
        '.global el0_test_code_canary\n.set el0_test_code_canary,0x90080\n'+
        '.global execution_watchdog_spin, syscall_diag_bad_fault, console_completion_fixture\n'
        '.set execution_watchdog_spin, 0x90000\n'
        '.set syscall_diag_bad_fault, 0x90004\n'
        '.set console_completion_fixture, 0x90008\n'
        '.section .note.GNU-stack,"",@progbits\n')
    if not ram_only:
      catalogue_check=work/"catalogue-check"
      run(cc+["-std=gnu17","-O2","-Wall","-Wextra","-Werror","-fno-pie","-no-pie",
          "-Isrc","-I"+str(work),"tools/application_catalogue_test.c",str(backing),
          "-o",str(catalogue_check)])
      run([str(catalogue_check)])
      # Validate each singleton using the same actual catalogue implementation.
      saved_header=(work/"application.build.h").read_text()
      saved_catalogue=(work/"application.catalogue.inc").read_text()
      saved_backing=backing.read_text()
      for index,name in enumerate(("diagnostic","console")):
        selector=2 if name=="diagnostic" else 1
        (work/"application.build.h").write_text(saved_header.replace(
            "APPLICATION_BUILD_COUNT 2U","APPLICATION_BUILD_COUNT 1U").replace(
            "APPLICATION_BUILD_MASK 6U","APPLICATION_BUILD_MASK "+str(1<<selector)+"U"))
        declarations=saved_catalogue.split('static const application_t')[0]
        (work/"application.catalogue.inc").write_text(declarations+
            'static const application_t catalogue[]={\n'+entries[index]+'\n};\n')
        backing.write_text(saved_backing.replace('__application_storage_start:\n','').replace(
            '__application_storage_end:\n','')+
            '.set __application_storage_start,__application_'+name+'_start\n'+
            '.set __application_storage_end,__application_'+name+'_end\n')
        run(cc+["-std=gnu17","-O2","-Wall","-Wextra","-Werror","-fno-pie","-no-pie",
            "-Isrc","-I"+str(work),"tools/application_catalogue_test.c",str(backing),
            "-o",str(catalogue_check)])
        run([str(catalogue_check)])
      (work/"application.build.h").write_text(saved_header)
      (work/"application.catalogue.inc").write_text(saved_catalogue)
      backing.write_text(saved_backing)
      # Real mmu_init(), including its pre-publication registry validation.
      # Native models replace only register/AT/barrier and alias boundaries.
      boot = work / "mmu-boot-check"
      boot_backing = work / "boot-backing.S"
      boot_storage = backing.read_text().replace(".set __image_phys_end, 0x2fc000\n", "")
      boot_backing.write_text(boot_storage)
      high = 0xffffff8000000000
      symbols = {"__image_phys_start": 0x80000,
          "__image_protected_blocks": 2, "__image_protected_end": 0x400000,
          "__boot_ram_l2_phys": 0x10000, "__boot_protected_l3_phys": 0x20000,
          "__boot_upper_phys": 0x30000, "boot_test_vectors": high+0x81800}
      for region, first, last in [("text",0x81000,0x90000),
          ("rodata",0x91000,0x140000),("data",0x140000,0x141000),
          ("bss",0x141000,0x2f8000),("stack",0x2f8000,0x2fc000)]:
        start, end = (("bottom", "top") if region=="stack" else
                      ("start", "end"))
        symbols["boot_test_"+region+"_"+start]=high+first
        symbols["boot_test_"+region+"_"+end]=high+last
      boot_command = cc + ["-std=gnu17","-O2","-g","-Wall","-Wextra",
          "-Werror","-fno-pie","-no-pie","-mcmodel=large",
          "-ffunction-sections","-fdata-sections","-Wl,--gc-sections",
          "-Isrc","-I"+str(work),"tools/mmu_boot_test.c",
          "src/application_image.c","src/user_space.c",
          "src/user_space_factory.c","src/page.c","src/kernel_map.c",
          "src/mmu_tables.c","src/kernel_roots.c","src/user_space_registry.c",
          "src/kernel_address.c",
          "-Wl,--wrap=kernel_pointer_physical","-Wl,--wrap=kernel_ram_pointer",
          "-Wl,--wrap=kernel_roots_users_valid",str(boot_backing),
          "-o",str(boot)]
      for protected in (1,2):
        selected_symbols=dict(symbols)
        selected_symbols['__image_protected_blocks']=protected
        selected_symbols['__image_protected_end']=protected*0x200000
        selected_symbols['__image_phys_end']=0x1fc000 if protected==1 else 0x2fc000
        if protected==1:
          selected_symbols.update(boot_test_bss_end=high+0x1f8000,
              boot_test_stack_bottom=high+0x1f8000,boot_test_stack_top=high+0x1fc000)
        selected_command=boot_command+['-Wl,--defsym,'+name+'='+hex(value)
            for name,value in selected_symbols.items()]
        if protected==1: selected_command+=['-DBOOT_IDLE_PA=0x150000','-DBOOT_UPPER_PA=0x160000']
        for capacity in (2,4,6):
          for development in [1,0]:
            run(selected_command+["-UORGOS_DEVELOPMENT",
                "-DORGOS_DEVELOPMENT="+str(development),"-UPROCESS_CAPACITY",
                "-DPROCESS_CAPACITY="+str(capacity)]+
                (["src/development/foreground_timing.c"] if development else []))
            for case in [[],["bad-idle"],["bad-bootstrap"],["empty-registry"]]:
              run([str(boot)]+case)
      if boot_only:
        return
    executable = work / "capacity-check"
    capacity_command = cc + ["-std=gnu17", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
        "-ffunction-sections", "-fdata-sections", "-fno-pie", "-no-pie",
        "-Wl,--gc-sections", "-Isrc", "-I" + str(work),
        "src/application_image.c", "src/kernel_map.c", "src/user_space.c", "src/user_space_factory.c", "src/page.c", "src/el0_stack.c", "src/mmu_tables.c",
        "src/kernel_user_code.c", "tools/process_context_test.c", "src/user_memory.c",
        "src/execution_watchdog.c",
        "src/instance_resources.c", "src/midi_resources.c",
        "src/midi_provision_authority.c", "src/instance_authority.c",
        "src/terminal.c", "src/usb_policy_authority.c", "src/usb_hardware_authority.c", "src/usb_requests.c", "src/midi_policy_authority.c",
        "src/memory_observation_authority.c", "src/system_authority.c",
        "tools/kernel_ram_test.c" if ram_only else "tools/application_capacity_test.c",
        str(backing), "-o",
        str(executable)]
    capacity_command += ["src/kernel_roots.c","src/user_space_registry.c",
        "src/user_space_probe.c","src/development/foreground_timing.c"]
    run(capacity_command)
    run([str(executable)])
    if ram_only:
      return
    # Production constructs factory hierarchies without diagnostic RX leaves.
    run([x for x in capacity_command if x != "src/development/foreground_timing.c"] +
        ["-UORGOS_DEVELOPMENT", "-DORGOS_DEVELOPMENT=0"])
    run([str(executable)])
    production_factory = work / "production-factory-check"
    production_command = [
        "tools/runtime_factory_production_test.c"
        if x == "tools/application_capacity_test.c" else
        str(production_factory) if x == str(executable) else x
        for x in capacity_command]
    run([x for x in production_command if x != "src/development/foreground_timing.c"] +
        ["-UORGOS_DEVELOPMENT", "-DORGOS_DEVELOPMENT=0", "-DRUNTIME_FACTORY_TEST"])
    run([str(production_factory)])
    for capacity in (4,6):
      run([x for x in production_command if x != "src/development/foreground_timing.c"] +
          ["-UORGOS_DEVELOPMENT","-DORGOS_DEVELOPMENT=0","-DRUNTIME_FACTORY_TEST",
           "-UPROCESS_CAPACITY","-DPROCESS_CAPACITY="+str(capacity)])
      run([str(production_factory)])
    # Same checked payload and mapping setup, with modeled transitions/RX
    # boundaries to exercise actual lifetime and resource-owner code.
    lifetime = work / "lifetime-check"
    lifetime_command = cc + ["-std=gnu17", "-O2", "-g", "-Wall", "-Wextra", "-Werror",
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
        "-I" + str(work), "src/application_image.c", "src/kernel_map.c", "src/user_space.c", "src/user_space_factory.c", "src/page.c", "src/el0_stack.c",
        "src/mmu_tables.c", "src/kernel_user_code.c", "tools/process_context_test.c",
        "src/execution_watchdog.c", "src/kernel_status.c", "tools/serial_execution_test.c",
        "src/user_memory.c", "src/instance_resources.c", "src/midi_resources.c",
        "src/midi_provision_authority.c",
        "src/instance_authority.c", "src/terminal.c",
        "src/usb_policy_authority.c", "src/usb_hardware_authority.c", "src/usb_requests.c", "src/midi_policy_authority.c", "src/ipc_usb.c", "src/syscall.c", "src/development/foreground_timing.c",
        "src/ipc_midi_policy.c", "src/ipc_system_msi_policy.c",
        "src/memory_observation_authority.c", "src/system_authority.c",
        "src/ipc_console.c", "common/format.c", "tools/application_capacity_test.c", "tools/instance_lifetime_test.c",
        str(backing), "-o", str(lifetime)]
    lifetime_command += ["src/kernel_roots.c","src/user_space_registry.c",
        "src/user_space_probe.c"]
    run(lifetime_command)
    run([str(lifetime)])
    factory = work / "runtime-space-check"
    factory_command = [str(factory) if x == str(lifetime) else x
                       for x in lifetime_command]
    factory_command += ["-DRUNTIME_FACTORY_TEST",
        "src/development/space_factory.c", "src/development/processes.c",
        "src/development/multiprocess.c","src/development/console_peers.c",
        "src/development/el0_diag_support.c",
        "-Wl,--wrap=page_alloc",
        "-Wl,--wrap=page_alloc_run", "-Wl,--wrap=page_free_run",
        "-Wl,--wrap=mmu_space_init", "-Wl,--wrap=mmu_space_link_table",
        "-Wl,--wrap=mmu_space_map", "-Wl,--wrap=mmu_space_seal",
        "-Wl,--wrap=kernel_user_build", "-Wl,--wrap=kernel_user_valid",
        "-Wl,--wrap=mmu_register_user_space",
        "-Wl,--wrap=user_space_attach",
        "-Wl,--wrap=kernel_user_instruction_valid"]
    run(factory_command)
    run([str(factory)])
    # Fixed pair regressions retain capacity two deliberately. Exercise the
    # same actual mechanisms and finite coordinator at normal and higher
    # capacities, with the real IPC transport/endpoint/echo implementation.
    for capacity in (4,6):
      run(factory_command+["-UPROCESS_CAPACITY","-DPROCESS_CAPACITY="+str(capacity),
          "-DMULTIPROCESS_CAPACITY_TEST","src/ipc.c","src/ipc_endpoints.c",
          "src/ipc_echo.c","src/ipc_time.c","src/ipc_process.c"])
      run([str(factory)])
    run(factory_command+["-DPROCESS_RELEASE_FAILURE_TEST","tools/process_observation_test.c"])
    run([str(factory)])
    run(factory_command+["-DPROCESS_CREATION_QUARANTINE_TEST","tools/process_observation_test.c",
        "-UPROCESS_CAPACITY","-DPROCESS_CAPACITY=4"])
    run([str(factory)])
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
        "-I" + str(work), "src/application_image.c", "src/kernel_map.c", "src/user_space.c", "src/user_space_factory.c", "src/page.c", "src/el0_stack.c",
        "src/mmu_tables.c", "src/kernel_user_code.c", "tools/process_context_test.c",
        "src/execution_watchdog.c", "src/kernel_status.c", "tools/serial_execution_test.c",
        "src/user_memory.c", "src/instance_resources.c", "src/midi_resources.c",
        "src/midi_provision_authority.c",
        "src/instance_authority.c", "src/terminal.c",
        "src/usb_policy_authority.c", "src/usb_hardware_authority.c", "src/usb_requests.c", "src/midi_policy_authority.c", "src/ipc_usb.c", "src/syscall.c", "src/development/foreground_timing.c",
        "src/ipc_midi_policy.c", "src/ipc_system_msi_policy.c",
        "src/memory_observation_authority.c", "src/system_authority.c",
        "src/ipc_console.c", "common/format.c", "tools/application_capacity_test.c", "tools/instance_lifetime_test.c",
        "src/kernel_roots.c","src/user_space_registry.c","src/user_space_probe.c",
        "tools/midi_native_lifetime.c", "src/midi_ports.c", "src/midi_port_io.c",
        "src/midi_input.c", "src/midi_usb_bridge.c", "src/midi_stream.c", "src/usb_midi.c",
        str(backing), "-o", str(native_lifetime)])
    run([str(native_lifetime)])
    print("Application capacity: linker/package bounds and padding PASS")


if __name__ == "__main__":
  main()
