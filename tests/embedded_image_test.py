#!/usr/bin/env python3
"""Static embedding and dependency acceptance in a disposable build tree."""

import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

from build_support import build_dir, kernel_dir, user_dir

ROOT = Path(__file__).resolve().parents[1]
kernel_link = "-o " + str(build_dir() / "kernel8.elf")
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools"))
from user_image import Elf  # noqa: E402


def audit(work, app="acceptance"):
  kernel = Elf(work / build_dir(app) / "kernel8.elf", 2)
  meta = json.loads((work / user_dir(app) / "application.json").read_text())
  payload = (work / user_dir(app) / "application.bin").read_bytes()
  start = kernel.symbol("__app_payload_start")
  end = kernel.symbol("__app_payload_end")
  rodata = kernel.named[".rodata"]
  page = meta["page_size"]
  assert start % page == 0 and end - start == len(payload)
  assert kernel.contents(rodata)[start - rodata[3]:end - rodata[3]] == payload
  raw = (work / "kernel8.img").read_bytes()
  # Derive the VA/PA delta from a real LOAD, not the application VMAs.
  segment = next(p for p in kernel.segments if p[3] == rodata[3])
  assert segment[1] == 4
  delta = segment[3] - segment[4]
  physical = start - delta
  image_start = kernel.symbol("__image_phys_start")
  assert raw[physical - image_start:physical - image_start + len(payload)] \
      == payload
  assert rodata[3] <= start < end <= rodata[3] + rodata[5]
  descriptor = kernel.symbol("application_image")
  expected = [meta["entry"]]
  for key in ("text", "rodata"):
    region = meta["regions"][key]
    expected.extend(region[name] for name in
                    ("start", "end", "mapping_end", "capacity_end",
                     "payload_offset"))
    expected.append(start + region["payload_offset"])
  data = meta["regions"]["data"]
  expected.extend((data["start"], data["file_size"], data["payload_offset"],
                   start + data["payload_offset"]))
  for bounds in (meta["regions"]["bss"], meta["private_writable"],
                 meta["stack"]):
    expected.extend((bounds["start"], bounds["end"]))
  expected.append(len(payload))
  offset = descriptor - rodata[3]
  observed = struct.unpack_from("<" + "Q" * len(expected),
                                kernel.contents(rodata), offset)
  assert observed == tuple(expected)
  immutable_end = start + data["payload_offset"]
  for name, (value, size, index, info) in kernel.symbols.items():
    if size and info & 15 in (1, 2):
      assert not (value < immutable_end and value + size > start), name
  private = kernel.named[".user_data"]
  assert private[1] == 8 and private[5] == 2 * page
  names = ("__el0_stack_bottom", "__el0_stack1_bottom",
           "__app_data0_start", "__app_data1_start")
  pages = [kernel.symbol(name) for name in names]
  assert len(set(pages)) == 4 and all(pa % page == 0 for pa in pages)
  assert pages[2:] == [private[3], private[3] + page]
  image_end = kernel.symbol("__image_phys_end")
  assert image_end == private[3] + private[5] - delta <= kernel.symbol("__image_capacity")
  assert len(raw) < pages[2] - delta - image_start  # NOLOAD is not in file.
  assert kernel.symbols["user_pages"][1] == 2 * 5 * page
  assert kernel.symbols["kernel_idle_root"][1] == page
  capacity = kernel.symbol("__image_l3_capacity")
  blocks = (image_end - 1) // 0x200000 + 1
  assert kernel.symbol("__image_protected_blocks") == blocks
  assert kernel.symbol("__image_protected_end") == blocks * 0x200000
  assert kernel.symbols["upper_pages"][1] == (10 + capacity) * page
  assert kernel.named[".boot_tables"][5] == (13 + capacity) * page
  assert kernel.symbol("__app_code_bytes") == \
      meta["regions"]["text"]["end"] - meta["regions"]["text"]["start"]
  assert kernel.symbol("__app_constants_bytes") == \
      meta["regions"]["rodata"]["end"] - meta["regions"]["rodata"]["start"]
  assert kernel.symbol("__app_template_bytes") == data["file_size"]
  use = kernel.symbol("__kernel_code_bytes") + \
      kernel.symbol("__kernel_data_bytes")
  assert use <= image_end - image_start
  print("PASS: embedded bytes, descriptor, immutable page ownership, "
        "NOLOAD backing, table capacities and accounting")


def main():
  with tempfile.TemporaryDirectory(prefix="orgos-embedded-image-") as temp:
    work = Path(temp)
    for name in ("Makefile", "link.ld"):
      shutil.copyfile(ROOT / name, work / name)
    for name in ("src", "tools", "userspace", "common"):
      shutil.copytree(ROOT / name, work / name)
    env = dict(os.environ)
    env.pop("MAKEFLAGS", None)
    env.pop("MFLAGS", None)

    def make(*args, succeeds=True):
      result = subprocess.run(["make", *args], cwd=work, env=env,
                              capture_output=True, text=True)
      log = result.stdout + result.stderr
      assert (result.returncode == 0) == succeeds, log
      if succeeds:
        assert "warning:" not in log.lower(), log
      return log

    make("-j4", "all", "userspace")
    audit(work)
    image = work / build_dir() / "kernel8.img"
    modified = image.stat().st_mtime_ns
    log = make("-j4", "all", "userspace")
    assert image.stat().st_mtime_ns == modified and kernel_link \
        not in log
    print("PASS: unchanged build performs no kernel relink")
    for path in ("userspace/applications/acceptance/acceptance.c", "src/el0_layout.h",
                 "src/syscall_abi.h"):
      source = work / path
      original = source.read_text()
      source.write_text(original + "\n// Dependency probe.\n")
      log = make("-j4", "all", "userspace")
      assert kernel_link in log, log
      assert image.stat().st_mtime_ns != modified
      modified = image.stat().st_mtime_ns
      audit(work)
      source.write_text(original)
      make("-j4")
      print("PASS: application-to-kernel dependency:", path)
    for suffix, contents in (("bin", b"bad payload"),
                             ("json", b'{"entry":0}')):
      (work / user_dir() / ("application." + suffix)).write_bytes(contents)
      log = make("-j4", "all", "userspace", succeeds=False)
      assert "Userspace image rejected" in log
      assert not (work / kernel_dir() / "application.embed.o").exists()
      assert not (work / user_dir() / "application.image.inc").exists()
      assert kernel_link not in log
      make("-j4")
      audit(work)
      print("PASS: corrupt", suffix, "prevents kernel embedding/link")
    for generated in ("application.image.inc", "application.acceptance.h"):
      (work / user_dir() / generated).write_text("{0}\n")
      log = make("-j4", succeeds=False)
      assert "generated embedding inconsistent" in log
      assert not (work / kernel_dir() / "application.embed.o").exists()
      assert kernel_link not in log
      make("-j4")
      audit(work)
      print("PASS: corrupted", generated, "prevents kernel link")
    source = work / "userspace/applications/acceptance/acceptance.c"
    source.write_text(source.read_text() + "\ninvalid C!\n")
    log = make("-j4", succeeds=False)
    assert "error:" in log and kernel_link not in log
    assert not (work / kernel_dir() / "application.embed.o").exists()
    assert not (work / user_dir() / "application.bin").exists()
    print("PASS: application compilation failure invalidates embedding inputs")
    make("clean")
    assert not (work / "obj").exists()
    print("PASS: clean removes embedding artifacts")


if __name__ == "__main__":
  main()
