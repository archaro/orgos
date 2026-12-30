#!/usr/bin/env python3
"""Check/package OrgOS's fixed build-time ELF64 application contract.

This deliberately accepts one small static layout, not general ELF input.
Only Python's standard library and GNU objcopy are required.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import sys
sys.dont_write_bytecode = True
from application_manifest import application, APPLICATIONS
from application_compile import receipt


def require(condition, message):
  if not condition:
    raise ValueError(message)


class Elf:
  def __init__(self, path, kind):
    self.raw = Path(path).read_bytes()
    header = self.unpack("16sHHIQQQIHHHHHH", 0)
    require(header[0][:7] == b"\x7fELF\x02\x01\x01",
            "expected little-endian ELF64")
    require(header[1:4] == (kind, 183, 1),
            "expected AArch64 static ELF type " + str(kind))
    require(header[7] == 0 and header[8] == 64 and header[11] == 64,
            "unsupported ELF header/section format")
    self.entry = header[4]
    require(header[12] > 0 and header[13] < header[12],
            "missing ordinary section table")
    self.sections = [self.unpack("IIQQQQIIQQ", header[6] + i * 64)
                     for i in range(header[12])]
    names = self.contents(self.sections[header[13]])
    self.named = {}
    for section in self.sections[1:]:
      name = self.string(names, section[0])
      require(name not in self.named, "duplicate section " + name)
      self.named[name] = section
      if section[1] != 8:
        self.contents(section)
      require(section[1] not in (4, 6, 9, 11) or kind == 1 and
              section[1] in (4, 9), "dynamic/relocation section " + name)
      require(not section[2] & 0x400, "TLS section " + name)
    require(header[10] == 0 or header[9] == 56,
            "unsupported program header size")
    self.segments = [self.unpack("IIQQQQQQ", header[5] + i * 56)
                     for i in range(header[10])]
    self.symbols = {}
    for section in self.sections:
      if section[1] != 2:
        continue
      require(section[9] == 24 and section[5] % 24 == 0 and
              section[6] < len(self.sections), "invalid symbol table")
      strings = self.contents(self.sections[section[6]])
      for offset in range(section[4], section[4] + section[5], 24):
        name, info, other, index, value, size = self.unpack("IBBHQQ", offset)
        name = self.string(strings, name)
        if not name:
          continue
        require(index != 0 or kind == 1, "undefined symbol " + name)
        require(name not in self.symbols or
                info >> 4 == self.symbols[name][3] >> 4 == 0,
                "duplicate nonlocal symbol " + name)
        self.symbols[name] = (value, size, index, info)

  def unpack(self, fmt, offset):
    size = struct.calcsize("<" + fmt)
    require(0 <= offset <= len(self.raw) - size, "truncated ELF structure")
    return struct.unpack_from("<" + fmt, self.raw, offset)

  def contents(self, section):
    offset, size = section[4:6]
    require(offset <= len(self.raw) and size <= len(self.raw) - offset,
            "section outside ELF file")
    return self.raw[offset:offset + size]

  @staticmethod
  def string(table, offset):
    require(offset < len(table), "invalid ELF string offset")
    end = table.find(b"\0", offset)
    require(end >= offset, "unterminated ELF string")
    return table[offset:end].decode("ascii")

  def symbol(self, name):
    require(name in self.symbols, "missing symbol " + name)
    return self.symbols[name][0]


def contract(path):
  # CPP expands the authoritative header to numeric assignments. Do not
  # independently encode the address/capacity values in this checker.
  layout = dict((name, int(value, 0)) for name, value in re.findall(
      r"__layout_(\w+)\s*=\s*(0x[0-9a-fA-F]+|[0-9]+)\s*;",
      Path(path).read_text()))
  required = {"page_size", "text_start", "text_end", "rodata_start",
              "rodata_end", "data_start", "data_end", "stack_start",
              "stack_end", "guard_start"}
  require(set(layout) == required, "incomplete preprocessed layout")
  page = layout["page_size"]
  require(page > 0 and page & (page - 1) == 0, "invalid page size")
  for region in ("text", "rodata", "data", "stack"):
    start, end = layout[region + "_start"], layout[region + "_end"]
    require(start < end < 1 << 36 and start % page == end % page == 0,
            "invalid capacity/alignment: " + region)
  require(layout["guard_start"] + page == layout["stack_start"] and
          layout["stack_end"] <= layout["text_start"] and
          layout["text_end"] <= layout["rodata_start"] and
          layout["rodata_end"] <= layout["data_start"],
          "overlapping layout regions")
  require(page == 4096 and layout["stack_start"] % (512 * page) == 0 and
          layout["stack_end"] - layout["stack_start"] == page and
          layout["data_end"] - layout["stack_start"] <= 512 * page,
          "layout exceeds fixed user-window/stack geometry")
  return layout


def check_inputs(objects, dependencies, output, application_name, commands):
  spec=application(application_name)
  sources=spec["USER_SOURCES"]+spec["USER_SHARED_SOURCES"]+spec["USER_RUNTIME_SOURCES"]
  expected=[output/(source.removeprefix("userspace/")[:-2]+
      (".S.o" if source.endswith(".S") else ".o")) for source in sources]
  require([Path(p).resolve() for p in objects]==[p.resolve() for p in expected],
      "objects do not match selected source allowlist")
  require([Path(p).resolve() for p in dependencies]==[p.with_suffix(".d").resolve() for p in expected],
      "dependency/object association mismatch")
  require([Path(p).resolve() for p in commands]==[
      (output/"commands"/n).resolve() for n in ("c","memory","as","cpp","link")],
      "missing per-image command identities")
  require(json.loads((output/"application.build").read_text())==spec,
      "stale application manifest")
  receipts=[]
  for source,obj,dependency in zip(sources,objects,dependencies):
    kind="as" if source.endswith(".S") else "memory" if source=="common/memory.c" else "c"
    expected_receipt=receipt(obj,dependency,output/"commands"/kind)
    require(json.loads(Path(str(obj)+".receipt.json").read_text())==expected_receipt,
        "stale compiled source/header/command identity: "+source)
    receipts.append(expected_receipt)
  # No archive or library can be an approved input. The Makefile passes
  # only its explicit application objects, never kernel objects/exports.
  require(objects and len(objects) == len(dependencies), "missing inputs")
  for path in objects:
    require(Path(path).suffix == ".o" and
            Path(path).resolve().is_relative_to(output.resolve()),
            "unapproved support-library input")
    obj = Elf(path, 1)
    require(not obj.segments, "program headers in input object")
    for name, section in obj.named.items():
      if section[2] & 2:
        require(any(name == base or name.startswith(base + ".")
                    for base in (".text", ".rodata", ".data", ".bss")),
                "unexpected allocated input section " + name)
        require(not section[2] & 1 or not section[2] & 4,
                "writable/executable input section")
  kernel_sources = Path("src").resolve()
  application_sources = (Path("userspace/applications") / application_name).resolve()
  public_headers = {(Path("userspace/include") / name).resolve()
                    for name in ("stddef.h", "stdint.h", "stdbool.h",
                                 "limits.h", "string.h", "stdarg.h",
                                 "orgos/format.h", "orgos/runtime.h",
                                 "orgos/syscall.h", "orgos/ipc.h",
                                 "orgos/console.h", "orgos/time.h",
                                 "orgos/usb.h", "orgos/memory.h", "orgos/system.h",
                                 "orgos/observation.h", "orgos/midi.h")}
  public_headers |= {(output / "include" / name).resolve()
                     for name in ("syscall_abi.h", "ipc_abi.h",
                                  "console_abi.h", "time_abi.h", "usb_abi.h",
                                  "memory_abi.h", "evidence_abi.h", "system_abi.h",
                                  "observation_abi.h", "midi_abi.h")}
  public_headers.add(Path("common/format.h").resolve())
  runtime_sources = {Path("userspace/runtime", name).resolve()
                     for name in ("start.S", "syscall.S", "syscall.c", "ipc.c",
                                  "console.c", "time.c", "usb.c", "memory.c",
                                  "system.c", "observation.c",
                                  "usb_observation.c", "midi_observation.c", "midi_ports.c", "midi_io.c")}
  runtime_header = Path("userspace/runtime/internal.h").resolve()
  observation_header = Path("userspace/runtime/observation_internal.h").resolve()
  shared_sources = runtime_sources | {Path(name).resolve() for name in
                    ("common/memory.c", "common/format.c",
                     "userspace/image_layout.S")}
  for source,path in zip(sources,dependencies):
    # -MP emits extra empty header rules; only the first dependency rule
    # names files actually read. Build paths deliberately contain no spaces.
    rule = Path(path).read_text().replace("\\\n", " ").split("\n", 1)[0]
    files = [Path(name).resolve()
             for name in rule.split(":", 1)[1].split()]
    require(files and files[0]==Path(source).resolve() and (files[0] in shared_sources or
            files[0].is_relative_to(application_sources)),
            "unapproved application source dependency")
    for path in files:
      require(not path.is_relative_to(kernel_sources),
              "unapproved kernel header dependency " + str(path))
      require(path == files[0] or path in public_headers or
              path == runtime_header and files[0] in runtime_sources or
              path == observation_header and files[0] in {
                Path("userspace/runtime", n).resolve() for n in
                ("observation.c", "usb_observation.c", "midi_observation.c", "midi_ports.c", "midi_io.c")} or
              path.is_relative_to(application_sources) and
              path.suffix == ".h",
              "unapproved application dependency " + str(path))
  for staged in public_headers:
    if staged.parent == (output/"include").resolve():
      require(staged.read_bytes()==(Path("src")/staged.name).read_bytes(),
          "stale staged ABI header")
  return {"application":application_name,"manifest":spec,"objects":receipts,
      "commands":[json.loads(Path(path).read_text()) for path in commands]}


def inspect(elf, layout, entry):
  for name, value in layout.items():
    require(elf.symbol("__layout_" + name) == value,
            "ELF/layout mismatch: " + name)
  for name, (value, size, index, info) in elf.symbols.items():
    if index == 0xfff1:
      require(info & 15 == 4 or name in
              {"__layout_" + key for key in layout},
              "unapproved absolute symbol/export " + name)
    elif info & 15 in (1, 2):
      require(index < len(elf.sections), "invalid symbol section " + name)
      section = elf.sections[index]
      require(section[2] & 2 and section[3] <= value and
              value + size <= section[3] + section[5],
              "symbol outside application section " + name)
      region = next((key for key in ("text", "rodata", "data", "bss")
                     if elf.named.get("." + key) == section), None)
      if region is not None and size:
        start = elf.symbol("__app_" + region + "_start")
        end = elf.symbol("__app_" + region + "_end")
        require(start <= value <= end and size <= end - value,
                "symbol outside logical application content " + name)
  page = layout["page_size"]
  expected = {".text": (1, 6), ".rodata": (1, 2),
              ".data": (1, 3), ".bss": (8, 3)}
  data_start = elf.symbol("__app_data_start")
  data_end = elf.symbol("__app_data_end")
  bss_start = elf.symbol("__app_bss_start")
  bss_end = elf.symbol("__app_bss_end")
  require(data_start == layout["data_start"] and
          data_start <= data_end <= bss_start <= bss_end <= layout["data_end"],
          "BSS extent/capacity")
  for name, section in elf.named.items():
    if section[2] & 2:
      require(name in expected, "unexpected allocated section " + name)
  for name, (kind, flags) in expected.items():
    if ((name == ".data" and data_end == data_start or
         name == ".bss" and bss_start == layout["data_end"]) and
        name not in elf.named):
      continue
    require(name in elf.named, "missing section " + name)
    section = elf.named[name]
    require(section[1:3] == (kind, flags), "section type/flags: " + name)
    require(section[8] and section[8] & (section[8] - 1) == 0 and
            section[3] % section[8] == 0, "section alignment: " + name)
  require(len(elf.segments) == 3 and
          [p[:2] for p in elf.segments] == [(1, 5), (1, 4), (1, 6)],
          "expected exactly RX, R, RW static LOAD segments")
  payload = bytearray()
  regions = {}
  for index, name in enumerate(("text", "rodata")):
    section = elf.named["." + name]
    start, end = elf.symbol("__app_" + name + "_start"), elf.symbol(
        "__app_" + name + "_end")
    require(start == section[3] == layout[name + "_start"] and
            start <= end <= start + section[5] <= layout[name + "_end"],
            "section extent/capacity: " + name)
    require(name != "text" or end > start, "empty executable content")
    mapped = max(page, (end - start + page - 1) // page * page)
    require(section[5] == mapped and section[8] >= 4,
            "immutable mapping needs complete padded pages")
    require(not any(elf.contents(section)[end - start:]),
            "nonzero immutable page padding")
    require(elf.segments[index][2:] ==
            (section[4], start, len(payload), mapped, mapped, page),
            "inconsistent/overlapping LOAD payload: " + name)
    require(section[4] % page == start % page == len(payload) % page == 0,
            "invalid segment/payload alignment")
    regions[name] = {"start": start, "end": end,
                     "capacity_end": layout[name + "_end"],
                     "payload_offset": len(payload), "file_size": mapped,
                     "mapping_end": start + mapped}
    payload.extend(elf.contents(section))
  data_size = data_end - data_start
  data = elf.named.get(".data")
  if data is not None:
    require(data[3] == data_start and data[5] == data_size,
            "data payload contains BSS or incorrect file extent")
  # GNU ld emits p_offset=one page for the file-empty RW segment. Its
  # p_paddr still denotes the compact payload end, never an accessible byte.
  offset = data[4] if data is not None else page
  require(elf.segments[2][2:] ==
          (offset, data_start, len(payload), data_size,
           layout["data_end"] - data_start, page) and offset % page == 0,
          "inconsistent/overlapping LOAD payload: data")
  regions["data"] = {"start": data_start, "end": data_end,
                     "capacity_end": layout["data_end"],
                     "payload_offset": len(payload), "file_size": data_size}
  if data is not None:
    payload.extend(elf.contents(data))
  bss = elf.named.get(".bss")
  require((bss is None and bss_start == layout["data_end"]) or
          (bss is not None and bss[3] == bss_start and
           bss[3] + bss[5] == layout["data_end"]),
          "BSS NOBITS reservation extent")
  require(re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]*", entry) and
          elf.entry % 4 == 0 and
          regions["text"]["start"] <= elf.entry < regions["text"]["end"]
          and elf.entry == elf.symbol(entry),
          "invalid entry outside actual executable content")
  regions["bss"] = {"start": bss_start, "end": bss_end,
                    "reservation_end": layout["data_end"]}
  metadata = {"format": "orgos-static-user-image-v2", "entry": elf.entry,
              "entry_symbol": entry,
              "page_size": page, "regions": regions,
              "private_writable": {"start": layout["data_start"],
                                   "end": layout["data_end"]},
              "stack": {"start": layout["stack_start"],
                        "end": layout["stack_end"]},
              "guard": {"start": layout["guard_start"],
                        "end": layout["stack_start"]},
              "payload_size": len(payload),
              "payload_sha256": hashlib.sha256(payload).hexdigest(),
              "elf_sha256": hashlib.sha256(elf.raw).hexdigest()}
  return bytes(payload), metadata


def embedding_sources(metadata, output, name):
  require(name in APPLICATIONS,"invalid embedding selector")
  symbol="__application_"+name
  regions = metadata["regions"]
  lines = ['.section .application.'+name+', "a", %progbits', '.balign 4096',
           '.incbin "' + (output / 'application.bin').as_posix() + '"']
  for name, value in (
      ("code", regions["text"]["end"] - regions["text"]["start"]),
      ("constants", regions["rodata"]["end"] - regions["rodata"]["start"]),
      ("template", regions["data"]["file_size"]),
      ("immutable", regions["text"]["file_size"] +
       regions["rodata"]["file_size"])):
    lines += [".global " + symbol + "_"+name+"_bytes",
              ".set " + symbol + "_"+name+"_bytes, " + str(value)]
  lines += ['.section .note.GNU-stack, "", %progbits', '']
  identity = hashlib.sha256(json.dumps(metadata, sort_keys=True,
      separators=(",", ":")).encode()).digest()
  initializer = ["{", "  .identity = {{" +
      ",".join(hex(b) for b in identity) + "}},",
      "  .entry = " + hex(metadata["entry"]) + ","]
  for field, key in (("text", "text"), ("constants", "rodata")):
    region = regions[key]
    initializer += ["  ." + field + " = {",
                    *["    ." + name + " = " + hex(region[name]) + ","
                      for name in ("start", "end", "mapping_end",
                                   "capacity_end", "payload_offset")],
                    "    .backing = " + symbol + "_start + " +
                    hex(region["payload_offset"]) + ",", "  },"]
  data = regions["data"]
  initializer += ["  .data_start = " + hex(data["start"]) + ",",
                  "  .data_size = " + hex(data["file_size"]) + ",",
                  "  .data_offset = " + hex(data["payload_offset"]) + ",",
                  "  .data_template = " + symbol + "_start + " +
                  hex(data["payload_offset"]) + ","]
  for field, key in (("bss", "bss"), ("writable", "private_writable"),
                     ("stack", "stack")):
    region = regions[key] if key == "bss" else metadata[key]
    initializer += ["  ." + field + " = {" + hex(region["start"]) +
                    ", " + hex(region["end"]) + "},"]
  initializer += ["  .payload_size = " + str(metadata["payload_size"]) + ",",
                  "}", ""]
  result = {"application.embed.S": "\n".join(lines),
            "application.image.inc": "\n".join(initializer)}
  return result


def invalidate_embedding(output, kernel_output):
  for path in (output / "application.embed.S",
               output / "application.image.inc",
               kernel_output / ("application."+output.name+".o"),
               kernel_output / "application_image.o"):
    path.unlink(missing_ok=True)


def embedding(metadata, output, name):
  # Called only after validating ELF, payload, metadata and input receipts.
  sources = embedding_sources(metadata, output, name)
  for name, contents in sources.items():
    destination = output / name
    temporary = output / (name + ".tmp")
    temporary.write_text(contents)
    temporary.replace(destination)


def main():
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument("--mode", required=True, choices=("package", "check", "embed"))
  parser.add_argument("--application",required=True,choices=tuple(APPLICATIONS))
  parser.add_argument("--commands",nargs="+",required=True)
  parser.add_argument("--entry", required=True)
  parser.add_argument("--elf", required=True)
  parser.add_argument("--layout", required=True)
  parser.add_argument("--output", required=True)
  parser.add_argument("--kernel-output", required=True)
  parser.add_argument("--objcopy", default="aarch64-linux-gnu-objcopy")
  parser.add_argument("--objects", nargs="+", required=True)
  parser.add_argument("--dependencies", nargs="+", required=True)
  args = parser.parse_args()
  output = Path(args.output)
  kernel_output = Path(args.kernel_output)
  # Explicit sibling directories bound invalidation to the selected build.
  # Reject a broken path contract before deleting any generated artifacts.
  if (output.name != args.application or output.parent.name != "applications" or
      kernel_output.name != "kernel" or
      output.resolve().parent.parent != kernel_output.resolve().parent):
    parser.exit(1, "Invalid application/kernel artifact directories\n")
  products = [output / ("application." + suffix)
              for suffix in ("elf", "bin", "json")]
  try:
    if args.mode == "package":
      for path in products:
        path.unlink(missing_ok=True)
      invalidate_embedding(output, kernel_output)
    inputs=check_inputs(args.objects,args.dependencies,output,args.application,args.commands)
    elf = Elf(args.elf, 2)
    payload, metadata = inspect(elf, contract(args.layout), args.entry)
    metadata["build_inputs"]=inputs
    if args.mode == "package":
      with tempfile.TemporaryDirectory(dir=output) as temporary:
        temporary = Path(temporary)
        binary = temporary / "application.bin"
        subprocess.run([args.objcopy, "-O", "binary", args.elf, str(binary)],
                       check=True)
        require(binary.read_bytes() == payload, "objcopy payload mismatch")
        shutil.copyfile(args.elf, temporary / "application.elf")
        (temporary / "application.json").write_text(
            json.dumps(metadata, indent=2, sort_keys=True) + "\n")
        for path in products:
          (temporary / path.name).replace(path)
    require(products[0].read_bytes() == elf.raw, "published ELF mismatch")
    require(products[1].read_bytes() == payload, "invalid payload bytes")
    require(json.dumps(json.loads(products[2].read_text()), sort_keys=True) ==
            json.dumps(metadata, sort_keys=True),
            "metadata inconsistent with linked application")
    if args.mode == "embed":
      embedding(metadata, output,args.application)
    else:
      sources = embedding_sources(metadata, output,args.application)
      for name, contents in sources.items():
        path = output / name
        require(not path.exists() or path.read_text() == contents,
                "generated embedding inconsistent with metadata: " + name)
    print("Userspace image: validated (" + str(len(payload)) + " bytes)")
  except (ValueError, OSError, struct.error, subprocess.CalledProcessError,
          UnicodeError, IndexError) as error:
    for path in products:
      path.unlink(missing_ok=True)
    invalidate_embedding(output, kernel_output)
    parser.exit(1, "Userspace image rejected: " + str(error) + "\n")


if __name__ == "__main__":
  main()
