#!/usr/bin/env python3
"""Disposable generic ELF matrix and native production mechanism checks."""
import copy
import itertools
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

from build_support import APP_SOURCES, application_config, build_dir, user_dir

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools"))
from user_image import Elf, contract, inspect  # noqa: E402
from embedded_image_test import audit  # noqa: E402


def main():
  with tempfile.TemporaryDirectory(prefix="orgos-generic-") as temp:
    work = Path(temp)
    for name in ("Makefile", "link.ld"):
      shutil.copyfile(ROOT / name, work / name)
    for name in ("src", "tools", "userspace", "common"):
      shutil.copytree(ROOT / name, work / name)
    config = work / APP_SOURCES / "application.mk"
    original_config = config.read_text()
    generic_config = application_config("acceptance", "generic_entry", "none")
    config.write_text(generic_config)
    env = dict(os.environ)
    for key in ("MAKEFLAGS", "MFLAGS"):
      env.pop(key, None)

    def make(*targets, ok=True):
      result = subprocess.run(["make", "-j4", *targets], cwd=work, env=env,
                              text=True, capture_output=True)
      log = result.stdout + result.stderr
      assert (result.returncode == 0) == ok, log
      if ok:
        assert "warning:" not in log.lower(), log
      return log

    out = work / user_dir()
    elf = None
    negative_count = 0
    for constants, data, bss in itertools.product((0, 1), repeat=3):
      entry = ('.text\n.global generic_entry\n.type generic_entry,%function\n'
               'generic_entry: brk #0\n.size generic_entry,.-generic_entry\n')
      if constants:
        entry += '.section .rodata,"a",%progbits\n.quad 0x0102030405060708\n'
      if data:
        entry += '.data\n.byte 0x12,0x34,0x56\n'
      if bss:
        entry += '.bss\n.balign 8\n.skip 8\n'
      entry += '.section .note.GNU-stack,"",%progbits\n'
      (work / APP_SOURCES / "entry.S").write_text(entry)
      make("all", "userspace") if not any((constants, data, bss)) else make(
          "userspace", str(user_dir() / "application.image.inc"))
      meta = json.loads((out / "application.json").read_text())
      elf = Elf(out / "application.elf", 2)
      layout = contract(out / "application.ld")
      payload, observed = inspect(elf, layout, "generic_entry")
      assert meta == observed and meta["format"] == "orgos-static-user-image-v2"
      assert "acceptance_symbols" not in meta
      assert not any(name.startswith("acceptance_") for name in elf.symbols)
      assert not (out / "application.acceptance.h").exists()
      assert not (out / "application.acceptance.json").exists()
      regions = meta["regions"]
      assert regions["rodata"]["end"] - regions["rodata"]["start"] == constants * 8
      assert regions["rodata"]["file_size"] == 4096
      assert regions["data"]["file_size"] == data * 3
      assert regions["bss"]["end"] - regions["bss"]["start"] == bss * 8
      assert len(payload) == 8192 + data * 3
      assert payload == (out / "application.bin").read_bytes()
      assert elf.named[".rodata"][1:3] == (1, 2)
      assert not any(elf.contents(elf.named[".rodata"])[constants * 8:])
      assert elf.segments[2][5:7] == (data * 3, 4096)
      assert elf.named[".bss"][3] + elf.named[".bss"][5] == layout["data_end"]
      assert regions["data"]["payload_offset"] == 8192
      if not data:
        assert meta["payload_size"] == regions["data"]["payload_offset"]
      if not any((constants, data, bss)):
        audit(work)
        kernel = Elf(work / build_dir() / "kernel8.elf", 2)
        assert not any(n.startswith("acceptance_") for n in kernel.symbols)
        assert b"Application runtime: UNAVAILABLE" in kernel.raw
        assert b"Application execution: UNAVAILABLE" in kernel.raw
        assert b"Application termination: UNAVAILABLE" in kernel.raw
        assert b"Application admission generic " in kernel.raw
        assert b"IPC transport generic " in kernel.raw
        assert b"User-memory generic " in kernel.raw
        zero_elf = copy.deepcopy(elf)
        image_time = (work / "kernel8.img").stat().st_mtime_ns
        make("all", "userspace")
        assert image_time == (work / "kernel8.img").stat().st_mtime_ns
        print("PASS: generic kernel link, exact descriptor, tables and incremental build")
      # Compile the production validator with this actual generated descriptor
      # and payload, and the existing synthetic admission hardware fixture.
      (out / "generic_payload.inc").write_text(
          'const unsigned char __app_payload_start[PAYLOAD_SIZE] '
          '__attribute__((aligned(4096))) = {' +
          ','.join(str(b) for b in payload) + '};\n' +
          '__asm__(".global __app_payload_end\\n.set __app_payload_end, '
          '__app_payload_start+' + str(len(payload)) + '\\n");\n')
      exe = str(out / "native")
      subprocess.run([os.environ.get("HOST_CC", "cc"), "-std=gnu17", "-O2",
                      "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined",
                      "-fno-sanitize-recover=all", "-DTEST_GENERIC_IMAGE",
                      "-DAPPLICATION_ACCEPTANCE_DIAGNOSTICS=0",
                      "-DPAYLOAD_SIZE=" + str(len(payload)),
                      "-ffunction-sections", "-fdata-sections", "-Isrc",
                      "-I" + str(out), "tests/generic_image_host.c",
                      "src/el0_context_diag.c", "src/kernel_user_code.c",
                      "src/user_memory.c", "src/el0_diag_support.c",
                      "src/syscall.c", "-Wl,--gc-sections", "-o", exe],
                     cwd=ROOT, check=True)
      subprocess.run([exe], check=True)
      print("PASS: logical constants/data/BSS", constants, data, bss)

    def reject(label, change, base=None):
      nonlocal negative_count
      bad = copy.deepcopy(elf if base is None else base)
      change(bad)
      try:
        inspect(bad, layout, "generic_entry")
      except (ValueError, IndexError):
        negative_count += 1
        print("PASS: rejects", label)
      else:
        raise AssertionError("accepted " + label)

    def symbol(image, name, value):
      old = image.symbols[name]
      image.symbols[name] = (value, *old[1:])

    def section(image, name, index, value):
      old = list(image.named[name])
      old[index] = value
      image.named[name] = tuple(old)

    def segment(image, number, index, value):
      old = list(image.segments[number])
      old[index] = value
      image.segments[number] = tuple(old)

    reject("empty text", lambda x: symbol(x, "__app_text_end", layout["text_start"]))
    for label, value in (("entry outside text", layout["rodata_start"]),
                         ("entry in padding", layout["text_start"] + 4),
                         ("entry misaligned", layout["text_start"] + 1)):
      reject(label, lambda x, v=value: setattr(x, "entry", v))
    reject("wrong trusted entry", lambda x: symbol(x, "generic_entry", x.entry + 4))
    reject("missing constants", lambda x: x.named.pop(".rodata"))
    reject("NOBITS constants", lambda x: section(x, ".rodata", 1, 8))
    reject("short constants page", lambda x: section(x, ".rodata", 5, 4095))
    reject("logical constants overflow", lambda x: symbol(x, "__app_rodata_end",
                                                          layout["rodata_end"] + 1))
    reject("logical constants reversed", lambda x: symbol(x, "__app_rodata_end",
                                                          layout["rodata_start"] - 1))
    reject("wrong data file extent", lambda x: section(x, ".data", 5, 2))
    reject("bad logical BSS", lambda x: symbol(x, "__app_bss_end", layout["data_end"] + 1))
    reject("short NOBITS reservation", lambda x: section(x, ".bss", 5, 8))
    reject("wrong template offset", lambda x: segment(x, 2, 4, 8191))
    reject("inconsistent RW memory extent", lambda x: segment(x, 2, 6, 32))
    reject("writable constants", lambda x: section(x, ".rodata", 2, 3))
    reject("unknown allocated section", lambda x: x.named.update({".unknown": x.named[".text"]}))
    reject("nonzero immutable padding", lambda x: setattr(x, "raw",
        x.raw[:x.named[".rodata"][4] + 4095] + b'\x01' +
        x.raw[x.named[".rodata"][4] + 4096:]))
    reject("empty template offset", lambda x: segment(x, 2, 4, 8191), zero_elf)
    reject("empty template invented byte", lambda x: segment(x, 2, 5, 1), zero_elf)
    reject("empty logical constants nonzero backing", lambda x: setattr(x,
        "raw", x.raw[:x.named[".rodata"][4]] + b'\x01' +
        x.raw[x.named[".rodata"][4] + 1:]), zero_elf)
    # Real ELF parser failures, not only in-memory inspection mutations.
    raw = bytearray(elf.raw)
    section_table = struct.unpack_from("<Q", raw, 40)[0]
    for label, offset, fmt, value in (
        ("relocation", section_table + 64 + 4, "I", 4),
        ("architecture", 18, "H", 62), ("dynamic type", 16, "H", 3)):
      changed = bytearray(raw)
      struct.pack_into("<" + fmt, changed, offset, value)
      path = out / "bad.elf"
      path.write_bytes(changed)
      try:
        Elf(path, 2)
      except ValueError:
        negative_count += 1
      else:
        raise AssertionError(label)

    # Fill all capacities: logical full-page constants have no padding;
    # full private data can leave an absent/zero-size BSS reservation.
    (work / APP_SOURCES / "entry.S").write_text(
        '.text\n.global generic_entry\n.type generic_entry,%function\n'
        'generic_entry: brk #0\n.skip 16380\n'
        '.size generic_entry,.-generic_entry\n'
        '.section .rodata,"a",%progbits\n.fill 4096,1,0x5a\n'
        '.data\n.fill 4096,1,0xa5\n'
        '.section .note.GNU-stack,"",%progbits\n')
    make("userspace", str(user_dir() / "application.image.inc"))
    full = json.loads((out / "application.json").read_text())
    assert full["regions"]["bss"]["start"] == full["private_writable"]["end"]
    assert full["regions"]["bss"]["end"] == full["private_writable"]["end"]
    assert full["regions"]["rodata"]["end"] == full["regions"]["rodata"]["mapping_end"]
    assert full["payload_size"] == 24576
    print("PASS: full text/constants/private capacities and zero BSS reservation")
    (work / APP_SOURCES / "entry.S").write_text(entry)
    make("userspace", str(user_dir() / "application.image.inc"))
    # A stale header/json must fail a generic check and be removed together
    # with publishable artifacts, regardless of coincidental symbol names.
    for name in ("application.acceptance.h", "application.acceptance.json"):
      (out / name).write_text("stale")
      assert "stale acceptance metadata" in make("userspace-check", ok=False)
      assert not (out / name).exists()
      assert not (out / "application.bin").exists()
      make("userspace", str(user_dir() / "application.image.inc"))
    # Selection is tracked without clean; missing diagnostics cannot satisfy
    # the acceptance build. The normal objects are restored after this case.
    config.write_text(generic_config.replace(
        "USER_DIAGNOSTICS := none", "USER_DIAGNOSTICS := acceptance"))
    assert "acceptance entry selection" in make("userspace", ok=False)
    assert not (out / "application.acceptance.h").exists()
    config.write_text(generic_config.replace(
        "USER_DIAGNOSTICS := none", "USER_DIAGNOSTICS := acceptance").replace(
        "USER_ENTRY := generic_entry", "USER_ENTRY := acceptance_entry"))
    (work / APP_SOURCES / "entry.S").write_text(entry.replace(
        "generic_entry", "acceptance_entry"))
    assert "invalid acceptance symbol acceptance_call_resume" in make(
        "userspace", ok=False)
    config.write_text(original_config)
    shutil.copyfile(ROOT / APP_SOURCES / "entry.S", work / APP_SOURCES / "entry.S")
    make("all", "userspace")
    audit(work)
    for name in ("application.image.inc", "application.acceptance.h",
                 "application.acceptance.json"):
      (out / name).unlink()
      make("all", "userspace")
      assert (out / name).exists()
    # Obsolete schemas and mismatched diagnostic JSON fail closed.
    (out / "application.acceptance.json").write_text('{}')
    assert "acceptance metadata inconsistent" in make("userspace-check", ok=False)
    make("all", "userspace")
    meta = json.loads((out / "application.json").read_text())
    meta["format"] = "orgos-static-user-image-v1"
    (out / "application.json").write_text(json.dumps(meta))
    assert "metadata inconsistent" in make("userspace-check", ok=False)
    make("all", "userspace")
    # Switch back without cleaning: conditional .d prerequisites from the
    # prior acceptance build must not retain the generated acceptance header.
    config.write_text(generic_config)
    (work / APP_SOURCES / "entry.S").write_text(entry)
    make("all", "userspace")
    assert not (out / "application.acceptance.h").exists()
    print("PASS:", negative_count, "generic ELF negatives; diagnostic selection, "
          "staleness, regeneration and publication checks")


if __name__ == "__main__":
  main()
