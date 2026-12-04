#!/usr/bin/env python3
"""Disposable capacity dependencies and negative-link publication checks."""
import hashlib
from pathlib import Path
import subprocess
import tempfile

from build_support import build_dir, kernel_dir

from capacity_fixtures import build, copy_source, measurements

with tempfile.TemporaryDirectory(prefix="orgos-capacity-build-") as temp:
  work = Path(temp)
  copy_source(work)
  build(work)
  original = measurements(work)
  watched = [build_dir() / "kernel8.elf", Path("kernel8.img"),
             build_dir() / "kernel.ld"]
  watched += [kernel_dir() / name for name in
              ("boot.S.o", "mmu.o", "kernel_map.o", "main.o", "console_mmu.o")]
  before = {n: (work / n).stat().st_mtime_ns for n in watched}
  build(work)
  assert before == {n: (work / n).stat().st_mtime_ns for n in watched}
  print("PASS: unchanged parallel build preserves all capacity outputs")
  header = work / "src/kernel_image_layout.h"
  source = header.read_text()
  header.write_text(source.replace("0x01000000", "0x00800000"))
  build(work)
  reduced = measurements(work)
  assert int(reduced["symbols"]["__image_capacity"], 16) == 0x800000
  assert all((work / n).stat().st_mtime_ns != before[n] for n in watched)
  assert "#include" not in (work / build_dir() / "kernel.ld").read_text()
  print("PASS: capacity change rebuilds bootstrap, C, linker and firmware")
  header.write_text(source)
  build(work)
  assert measurements(work)["sha256"] == original["sha256"]

  def rejected(label, expected):
    old_image = (work / "kernel8.img").read_bytes()
    log = build(work, succeeds=False)
    assert expected in log, log[-8000:]
    assert not (work / build_dir() / "kernel8.elf").exists()
    assert (work / "kernel8.img").read_bytes() == old_image
    print("PASS:", label, "rejects link; no new firmware published")

  negative = work / "src/capacity_negative.c"
  negative.write_text('#include "kernel_image_layout.h"\n'
      'unsigned char excessive[KERNEL_IMAGE_LIMIT];\n')
  rejected("over-capacity reservation", "Physical image capacity")
  negative.unlink()
  build(work)
  boot = work / "src/boot.S"
  boot_source = boot.read_text()
  boot.write_text(boot_source.replace(
      ".skip KERNEL_IMAGE_L3_CAPACITY * 4096",
      ".skip (KERNEL_IMAGE_L3_CAPACITY - 1) * 4096"))
  rejected("insufficient bootstrap storage", "Bootstrap table capacity")
  boot.write_text(boot_source)
  build(work)
  mmu = work / "src/mmu.c"
  mmu_source = mmu.read_text()
  mmu.write_text(mmu_source.replace(
      "upper_pages[KERNEL_UPPER_TABLE_CAPACITY]",
      "upper_pages[KERNEL_UPPER_TABLE_CAPACITY - 1]"))
  rejected("insufficient permanent storage", "Permanent table capacity")
  mmu.write_text(mmu_source)
  build(work)
  linker = work / "link.ld"
  linker_source = linker.read_text()
  linker.write_text(linker_source.replace(
      ". = KERNEL_BASE + __el0_text_end;", ". = KERNEL_BASE + __el0_text_start;"))
  rejected("overlapping physical sections", "Physical section order")
  linker.write_text(linker_source)
  build(work)
  assert measurements(work)["sha256"] == original["sha256"]
  print("PASS: temporary source changes restored to the normal image")
