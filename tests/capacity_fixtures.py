#!/usr/bin/env python3
"""Build isolated physical-placement fixtures; never publish normal firmware."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from build_support import build_dir

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools"))
from user_image import Elf


def measurements(work):
  elf = Elf(work / build_dir() / "kernel8.elf", 2)
  base = 0xffffff8000000000
  names = ("__image_phys_end", "__image_protected_blocks",
           "__image_protected_end", "__image_capacity", "__bootstrap_content_end",
           "kernel_entry", "main", "exception_vectors", "__text_start",
           "__text_end", "__el0_text_start", "__app_payload_start",
           "__bss_phys_start", "__el0_stack_bottom", "__app_data0_start")
  symbols = {n: elf.symbol(n) for n in names}
  for n in ("capacity_fixture_early", "capacity_fixture_check",
            "capacity_fixture_constants", "capacity_fixture_zero",
            "capacity_fixture_written"):
    if n in elf.symbols:
      symbols[n] = elf.symbol(n)
  return {"symbols": {n: hex(v) for n, v in symbols.items()},
          "physical_symbols": {n: hex(v - base if v >= base else v)
                               for n, v in symbols.items()},
          "sections": {n: s[5] for n, s in elf.named.items() if s[2] & 2},
          "sha256": hashlib.sha256((work / "kernel8.img").read_bytes()).hexdigest()}


def copy_source(work):
  for name in ("Makefile", "link.ld"):
    shutil.copyfile(ROOT / name, work / name)
  for name in ("src", "tools", "userspace", "tests", "common"):
    shutil.copytree(ROOT / name, work / name,
                    ignore=shutil.ignore_patterns("__pycache__"))


def build(work, succeeds=True):
  result = subprocess.run(["make", "-j4", "all", "userspace"], cwd=work,
                          capture_output=True, text=True)
  log = result.stdout + result.stderr
  (work / "build.log").write_text(log)
  assert (result.returncode == 0) == succeeds, log[-10000:]
  if succeeds:
    assert "warning:" not in log.lower(), log
  return log


def main():
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument("--output", type=Path,
                      default=Path("/tmp/orgos-capacity-fixtures"))
  args = parser.parse_args()
  args.output.mkdir(parents=True, exist_ok=True)
  source_hash = hashlib.sha256()
  inputs = [ROOT / "Makefile", ROOT / "link.ld"]
  for directory in ("src", "tools", "userspace", "tests", "common"):
    inputs.extend(p for p in (ROOT / directory).rglob("*")
                  if p.is_file() and "__pycache__" not in p.parts)
  for path in sorted(inputs):
    source_hash.update(str(path.relative_to(ROOT)).encode() + b"\0")
    source_hash.update(path.read_bytes())
  manifest = {"source_sha256": source_hash.hexdigest(),
      "compiler": subprocess.check_output(["aarch64-linux-gnu-gcc", "--version"],
          text=True).splitlines()[0],
      "baseline": subprocess.check_output(
      ["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip(), "images": {}}
  for kind in ("immutable", "executable"):
    with tempfile.TemporaryDirectory(prefix="orgos-capacity-" + kind) as temp:
      work = Path(temp)
      copy_source(work)
      fixture = (ROOT / "tests/fixtures/capacity.c").read_text()
      size = "0x240000" if kind == "immutable" else "4096"
      (work / "src/capacity_fixture.c").write_text(
          "#define CAPACITY_CONSTANT_BYTES " + size + "\n" + fixture)
      main_c = work / "src/main.c"
      source = main_c.read_text()
      assert source.count("void main(void) {") == 1
      source = source.replace("void main(void) {", "void main(void) {\n"
          "  extern void capacity_fixture_early(void);\n"
          "  extern void capacity_fixture_check(void);\n"
          "  capacity_fixture_early();")
      source = source.replace("  kernel_memory_report();",
          "  capacity_fixture_check();\n  kernel_memory_report();")
      main_c.write_text(source)
      if kind == "executable":
        (work / "src/capacity_padding.S").write_text(
            '.section .text.capacity_padding,"ax"\n'
            '.fill 0x220000/4,4,0xd503201f\n'
            '.section .note.GNU-stack,"",%progbits\n')
        linker = work / "link.ld"
        linker.write_text(linker.read_text().replace(
            "    *(.text .text.*)",
            "    KEEP(*(.text.capacity_padding))\n    *(.text .text.*)"))
      build(work)
      result = measurements(work)
      result["configuration"] = {"kind": kind, "constant_bytes": size,
          "text_prefix_bytes": "0x220000" if kind == "executable" else "0"}
      pa = {n: int(v, 16) for n, v in result["physical_symbols"].items()}
      assert pa["__image_phys_end"] > 0x400000
      assert pa["__image_protected_blocks"] >= 3
      assert pa["__app_payload_start"] > 0x200000
      assert pa["__app_data0_start"] > 0x200000
      if kind == "executable":
        assert pa["main"] > 0x200000 and pa["kernel_entry"] > 0x200000
        assert pa["capacity_fixture_early"] > 0x200000
        assert pa["__el0_text_start"] > 0x200000
        assert pa["__text_start"] < 0x200000 < pa["__text_end"]
      destination = args.output / ("kernel8-capacity-" + kind + ".img")
      shutil.copyfile(work / "kernel8.img", destination)
      shutil.copyfile(work / build_dir() / "kernel8.elf",
                      destination.with_suffix(".elf"))
      shutil.copyfile(work / "build.log", destination.with_suffix(".log"))
      result["firmware"] = str(destination.resolve())
      manifest["images"][kind] = result
      print("PASS:", kind, "placement/build", result["sha256"], flush=True)
  if ((ROOT / build_dir() / "kernel8.elf").exists() and
      (ROOT / "kernel8.img").exists()):
    normal = measurements(ROOT)
    normal["configuration"] = {"kind": "normal", "command":
        "make clean && make -j4 all userspace && make userspace-check"}
    normal["firmware"] = str(ROOT / "kernel8.img")
    manifest["images"]["normal"] = normal
  (args.output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
  print("Hardware execution and audit timing pending; manifest:",
        args.output / "manifest.json")


if __name__ == "__main__":
  main()
