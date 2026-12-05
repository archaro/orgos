#!/usr/bin/env python3
"""Build-contract checks in a disposable tree; no application execution."""

import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile


from build_support import user_dir

ROOT = Path(__file__).resolve().parents[1]


def main():
  with tempfile.TemporaryDirectory(prefix="orgos-user-image-") as temporary:
    work = Path(temporary)
    shutil.copyfile(ROOT / "Makefile", work / "Makefile")
    for directory in ("userspace", "tools", "common"):
      shutil.copytree(ROOT / directory, work / directory)
    (work / "src").mkdir()
    for name in ("el0_layout.h", "syscall_abi.h", "ipc_abi.h"):
      shutil.copyfile(ROOT / "src" / name, work / "src" / name)
    env = dict(os.environ)
    # Do not inherit a parent make's jobserver or command-line overrides.
    env.pop("MAKEFLAGS", None)
    env.pop("MFLAGS", None)
    count = 0

    def make(*targets, succeeds=True):
      result = subprocess.run(["make", *targets], cwd=work, env=env,
                              text=True, capture_output=True)
      output = result.stdout + result.stderr
      assert (result.returncode == 0) == succeeds, output
      return output

    products = [work / user_dir() / ("application." + extension)
                for extension in ("elf", "bin", "json")]

    def rejected(label, expected, *targets):
      nonlocal count
      output = make(*targets, succeeds=False)
      assert expected in output, output
      assert not any(path.exists() for path in products), output
      count += 1
      print("PASS:", label)

    make("-j4", "userspace")
    make("userspace-check")
    assert "-c userspace/" not in make("userspace")
    print("PASS: clean parallel and unchanged incremental build")
    for path, expected in (
        ("userspace/applications/acceptance/acceptance.c", "-c userspace/applications/acceptance/acceptance.c"),
        ("userspace/applications/acceptance/acceptance.h", "-c userspace/applications/acceptance/acceptance.c"),
        ("src/syscall_abi.h", "-c userspace/applications/acceptance/entry.S"),
        ("src/ipc_abi.h", "-c userspace/applications/acceptance/acceptance.c"),
        ("src/el0_layout.h", "-include src/el0_layout.h"),
        ("userspace/application.ld.S", "-include src/el0_layout.h")):
      source = work / path
      original = source.read_text()
      source.write_text(original + "\n// Dependency probe.\n")
      assert expected in make("-j4", "userspace"), path
      source.write_text(original)
      make("userspace")
      print("PASS: dependency rebuild:", path)

    source = work / "userspace/applications/acceptance/acceptance.c"
    original = source.read_text()
    fixtures = (
        ("unresolved kernel symbol", "undefined reference", original.replace(
            "unsigned long acceptance_run(void) {",
            "extern void kernel_only(void);\n"
            "unsigned long acceptance_run(void) { kernel_only();")),
        ("unexpected allocated section", "unplaced orphan section",
         original + '\nconst long forbidden __attribute__((used,\n'
         '  section(".unexpected"))) = 1;\n'),
        ("constant capacity", "Application constants capacity",
         original + '\nconst char excessive[4097] '
         '__attribute__((used)) = {1};\n'),
        ("private data/BSS capacity", "Application data/BSS capacity",
         original + '\nchar excessive[4097];\n'),
        ("kernel header boundary", "unapproved kernel header dependency",
         original + '\n#include "../../../src/el0_layout.h"\n'),
        ("absolute kernel export", "unapproved absolute symbol/export",
         original + '\nasm(".global privileged_export\\n"\n'
         '    ".set privileged_export, 0xffffff8000000000");\n'),
        ("compile failure cleanup", "error:", original + "\ninvalid C!\n"))
    for label, expected, contents in fixtures:
      source.write_text(contents)
      rejected(label, expected, "-j4", "userspace")
      source.write_text(original)
      make("userspace")

    header = work / "userspace/applications/acceptance/acceptance.h"
    original_header = header.read_bytes()
    header.unlink()
    rejected("missing prerequisite cleanup", "acceptance.h", "userspace")
    header.write_bytes(original_header)
    make("userspace")

    for name, mutate in (
        ("payload corruption", lambda: products[1].write_bytes(b"bad")),
        ("metadata corruption", lambda: products[2].write_text(
            json.dumps({"entry": 0})))):
      mutate()
      rejected(name, "Userspace image rejected", "userspace-check")
      make("userspace")

    unchecked = work / user_dir() / "application.unchecked.elf"
    original_elf = unchecked.read_bytes()
    metadata = json.loads(products[2].read_text())
    # Architecture, ET_EXEC and entry-in-page-padding must all fail even
    # when the payload sections themselves are intact.
    for label, offset, fmt, value in (
        ("wrong architecture", 18, "H", 62),
        ("wrong executable type", 16, "H", 3),
        ("entry in executable padding", 24, "Q",
         metadata["regions"]["text"]["mapping_end"] - 4),
        ("misaligned entry", 24, "Q", metadata["entry"] + 1),
        ("writable executable segment", 64 + 4, "I", 7),
        ("overlapping payload segments", 64 + 56 + 24, "Q", 0)):
      raw = bytearray(original_elf)
      struct.pack_into("<" + fmt, raw, offset, value)
      unchecked.write_bytes(raw)
      rejected(label, "Userspace image rejected", "userspace")
      unchecked.write_bytes(original_elf)
      make("userspace")

    # Last byte of the text LOAD is padding, not executable content.
    text_file_offset = struct.unpack_from("<Q", original_elf, 64 + 8)[0]
    raw = bytearray(original_elf)
    raw[text_file_offset + metadata["regions"]["text"]["file_size"] - 1] = 1
    unchecked.write_bytes(raw)
    rejected("immutable final-page padding", "nonzero immutable page padding",
             "userspace")
    unchecked.write_bytes(original_elf)
    make("userspace")

    make("clean")
    assert not (work / "obj").exists()
    assert not (work / "kernel8.img").exists()
    print("PASS: clean removes all application artifacts")
    make("-j4", "userspace")
    make("userspace-check")
    print("PASS:", count, "negative cases; final clean application build")


if __name__ == "__main__":
  main()
