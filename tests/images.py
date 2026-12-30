"""Checked embedded images for native process and boot fixtures."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from user_image import Elf, contract, embedding_sources, inspect


def prepare(work):
    cross = os.environ.get("CROSS", "aarch64-linux-gnu-")
    script = work / "application.ld"
    subprocess.run([cross + "gcc", "-E", "-P", "-x", "c", "-include",
                    "src/el0_layout.h", "-DAPPLICATION_ENTRY=_start",
                    "userspace/application.ld.S", "-o", str(script)], check=True)
    layout = contract(script)
    for name, value in [("diagnostic", "0x35"), ("console", "0x47")]:
        source = work / (name + ".S")
        source.write_text(
            '.section .text.entry,"ax"\n.global _start\n_start: ret\n'
            '.space 4096\n.section .rodata,"a"\n.fill 4119,1,' + value +
            '\n.section .data,"aw"\n.fill 8229,1,' + value +
            '\n.section .bss,"aw",%nobits\n.space 4113\n'
            '.section .note.GNU-stack,"",%progbits\n')
        obj, elf = work / (name + ".o"), work / (name + ".elf")
        subprocess.run([cross + "gcc", "-c", str(source), "-o", str(obj)],
                       check=True)
        subprocess.run([cross + "ld", "-T", str(script),
                        "--orphan-handling=error", "--build-id=none", "-z",
                        "max-page-size=4096", str(obj), "-o", str(elf)],
                       check=True)
        payload, metadata = inspect(Elf(elf, 2), layout, "_start")
        folder = work / name
        folder.mkdir()
        (folder / "application.bin").write_bytes(payload)
        (folder / "application.image.inc").write_text(
            embedding_sources(metadata, folder, name)["application.image.inc"])
    (work / "application.build.h").write_text(
        "#pragma once\n#define APPLICATION_BOOT_CONSOLE 1\n"
        "#define DEVELOPMENT_TEST_SELECTOR APPLICATION_DIAGNOSTIC\n"
        "#define APPLICATION_BUILD_COUNT 2U\n#define APPLICATION_BUILD_MASK 6U\n")
    entries, storage = [], []
    for name in ("diagnostic", "console"):
        symbol = "__application_" + name
        entries.append('  {.selector=APPLICATION_' + name.upper() +
                       ',.name="' + name + '",.payload_start=' + symbol +
                       '_start,.payload_end=' + symbol + '_end,.image=\n'
                       '#include "' + name + '/application.image.inc"\n},')
        storage.append('.global ' + symbol + '_start,' + symbol + '_end\n'
                       '.balign 4096\n' + symbol + '_start:\n.incbin "' +
                       str(work / name / 'application.bin') + '"\n' +
                       symbol + '_end:\n')
    (work / "application.catalogue.inc").write_text(
        'extern const unsigned char __application_diagnostic_start[], '
        '__application_diagnostic_end[], __application_console_start[], '
        '__application_console_end[];\nstatic const application_t catalogue[]={\n'
        + '\n'.join(entries) + '\n};\n')
    backing = work / "images.S"
    backing.write_text(
        '.section .rodata\n.balign 4096\n'
        '.global __application_storage_start,__application_storage_end\n'
        '__application_storage_start:\n' + ''.join(storage) +
        '__application_storage_end:\n'
        '.global __el0_text_start,__el0_text_end\n'
        '.set __el0_text_start,0x90000\n.set __el0_text_end,0x91000\n'
        '.section .note.GNU-stack,"",@progbits\n')
    return str(backing)


def boot_symbols():
    high = 0xffffff8000000000
    values = {"__image_phys_start": 0x80000, "__image_phys_end": 0x2fc000,
              "__image_protected_blocks": 2, "__image_protected_end": 0x400000,
              "__boot_ram_l2_phys": 0x10000,
              "__boot_protected_l3_phys": 0x20000,
              "__boot_upper_phys": 0x30000,
              "boot_test_vectors": high + 0x81800}
    for region, first, last in [("text", 0x81000, 0x90000),
                               ("rodata", 0x91000, 0x140000),
                               ("data", 0x140000, 0x141000),
                               ("bss", 0x141000, 0x2f8000),
                               ("stack", 0x2f8000, 0x2fc000)]:
        start, end = ("bottom", "top") if region == "stack" else ("start", "end")
        values["boot_test_" + region + "_" + start] = high + first
        values["boot_test_" + region + "_" + end] = high + last
    return ["-Wl,--defsym," + name + "=" + hex(value)
            for name, value in values.items()]
