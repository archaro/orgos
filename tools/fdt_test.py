#!/usr/bin/env python3
"""Exercise production FDT traversal/relocation with modeled physical aliases."""
import copy
import json
import os
from pathlib import Path
import shlex
import struct
import subprocess
import tempfile


def word(value):
    return struct.pack(">I", value)


def cells(*values):
    return b"".join(word(value) for value in values)


def number(value, width):
    return value.to_bytes(4 * width, "big")


class Tree:
    def __init__(self):
        self.data = bytearray()
        self.strings = bytearray()
        self.names = {}

    def token(self, value):
        self.data += word(value)
        return self

    def begin(self, name=""):
        self.token(1)
        self.data += name.encode() + b"\0"
        self.data += b"\0" * (-len(self.data) % 4)
        return self

    def prop(self, name, value):
        if name not in self.names:
            self.names[name] = len(self.strings)
            self.strings += name.encode() + b"\0"
        self.data += cells(3, len(value), self.names[name]) + value
        self.data += b"\0" * (-len(self.data) % 4)
        return self

    def geometry(self, address, size):
        return self.prop("#address-cells", word(address)).prop("#size-cells", word(size))

    def end(self):
        return self.token(2)

    def finish(self):
        return self.end().token(9)

    def blob(self, reservations=(), terminate_reservations=True):
        reserved = b"".join(struct.pack(">QQ", a, n) for a, n in reservations)
        if terminate_reservations:
            reserved += b"\0" * 16
        start = 40 + len(reserved)
        strings = start + len(self.data)
        total = strings + len(self.strings)
        header = cells(0xd00dfeed, total, start, strings, 40, 17, 16, 0,
                       len(self.strings), len(self.data))
        return header + reserved + self.data + self.strings


DMA = [0x02000000, 4, 0, 0, 0, 0, 0xc0000000]


def pcie(tree, payload=DMA, scb=None, compatible=b"brcm,bcm2711-pcie\0",
         geometry=(3, 2)):
    tree.begin("pcie@7d500000").geometry(*geometry).prop("compatible", compatible)
    if payload is not None:
        tree.prop("dma-ranges", payload if isinstance(payload, bytes) else cells(*payload))
    if scb is not None:
        tree.prop("brcm,scb-sizes", scb if isinstance(scb, bytes) else cells(*scb))
    return tree.end()


def memory(cells=(2, 2), banks=(), reservations=()):
    return {"cells": list(cells), "banks": [list(b) for b in banks],
            "reservations": [list(r) for r in reservations]}


def dma(payload=DMA, scb=(), geometry=(3, 2, 2)):
    return {"cells": list(geometry), "dma": list(payload), "scb": list(scb)}


def result(mem=None, pci=None, walked=True, initialized=True, relocated=True):
    return {"init": initialized, "relocated": relocated,
            "walk": walked if relocated else None, "memory": mem, "dma": pci}


def fixtures():
    cases = []

    def add(name, tree, expected, **options):
        blob = tree.blob(**options) if isinstance(tree, Tree) else bytes(tree)
        cases.append((name, blob, expected))

    t = Tree().begin().geometry(2, 2)
    banks = [(0, 0x40000000), (0x100000000, 0x40000000)]
    t.begin("memory@0").prop("reg", b"".join(number(a, 2) + number(n, 2)
                                             for a, n in banks)).end()
    t.begin("reserved-memory").geometry(1, 1).begin("test@100000")
    t.prop("reg", cells(0x100000, 4096)).end().end()
    pcie(t).finish()
    representative = copy.deepcopy(t)
    reference = t.blob(reservations=[(0x2000, 4096)])
    golden = result(memory(banks=banks, reservations=[(0x2000, 4096, 0),
                     (0x100000, 4096, 1)]), dma())
    add("combined", reference, golden)
    add("bundled-dtb", Path("boot/bcm2711-rpi-4-b.dtb").read_bytes(),
        result(memory((2, 1), reservations=[(0, 4096, 0)]),
               dma([0x02000000, 0, 0, 0, 0, 0, 0xc0000000])))

    # Independent expected tuples, including every supported reg cell width.
    for ac in (1, 2):
        for sc in (1, 2):
            a, n = (0x12345000 if ac == 1 else 0x112345000), (4096 if sc == 1 else 0x100001000)
            t = Tree().begin().geometry(ac, sc).begin("memory")
            t.prop("reg", number(a, ac) + number(n, sc)).end().finish()
            add(f"memory-{ac}-{sc}", t, result(memory((ac, sc), [(a, n)])))
    t = Tree().begin().begin("memory@0").prop("reg", number(0x100000000, 2) + number(4096, 2)).end()
    t.geometry(2, 2).finish()
    add("root-cells-after-child", t, result(walked=False))
    t = Tree().begin().geometry(1, 1).geometry(2, 2).begin("memory@0")
    t.prop("reg", number(0x100000000, 2) + number(4096, 2)).end().finish()
    add("duplicate-root-cells", t, result())
    for name in ("#address-cells", "#size-cells"):
        for length in (0, 1, 3, 5, 8):
            for parent in (False, True):
                t = Tree().begin().geometry(2, 2)
                pcie(t).begin("later")
                if parent:
                    t.begin("nested")
                t.prop(name, b"x" * length)
                if parent:
                    t.end()
                t.end().finish()
                add(f"non-cell-property-{name}-{length}-{parent}", t, result())
        for repeated in (1, 2):
            t = Tree().begin().geometry(2, 2)
            pcie(t).begin("later").geometry(1, 1).prop(name, word(repeated)).end().finish()
            add(f"duplicate-cell-property-{name}-{repeated}", t, result())
    # The ordering rule applies at every depth, including after a NOP.
    for depth in (0, 1, 30):
        t = Tree().begin()
        for _ in range(depth):
            t.begin("bus")
        t.begin("child").end().token(4).prop("opaque", b"")
        for _ in range(depth):
            t.end()
        t.finish()
        add(f"property-after-child-depth-{depth}", t, result(walked=False))
    # Closing a descendant must not mark its following sibling as having children.
    t = Tree().begin().begin("bus").begin("child").end().end()
    t.begin("sibling").prop("opaque", b"").begin("nested").prop("opaque", b"").end().end().finish()
    add("sibling-property-phase", t, result(memory((2, 1))))
    # Each parent supplies its own encoding, independently of its ancestors.
    for ac, sc in ((1, 1), (1, 2), (2, 2)):
        t = Tree().begin().geometry(ac, sc).begin("reserved-memory").begin("test")
        t.prop("reg", number(0x100000000, 2) + word(4096)).end().end().finish()
        add(f"default-reservation-cells-{ac}-{sc}", t,
            result(memory((ac, sc), reservations=[(0x100000000, 4096, 1)])))
    t = Tree().begin().begin("memory").prop("reg", number(0x100000000, 2) + word(4096)).end().finish()
    add("default-root-cells", t, result(memory((2, 1), [(0x100000000, 4096)])))
    for ac, sc in ((0, 1), (3, 1), (1, 0), (1, 3)):
        t = Tree().begin().geometry(ac, sc)
        pcie(t).finish()
        add(f"unsupported-memory-cells-{ac}-{sc}", t,
            result(pci=dma(geometry=(3, ac, 2))))
    for value in (None, b"", bytes(16)):
        t = Tree().begin().geometry(2, 2).begin("memory@0")
        if value is not None:
            t.prop("reg", value)
        t.end().finish()
        add(f"empty-memory-{value!r}", t, result(memory()))
    t = Tree().begin().geometry(2, 2).begin("memory@0").prop("reg", b"bad").end().finish()
    add("partial-reg-tuple", t, result())
    t = Tree().begin().geometry(2, 2).begin("memory@0")
    t.prop("reg", number(0xffffffffffffffff, 2) + number(1, 2)).end().finish()
    add("overflowing-bank", t, result())
    for count in (16, 17):
        entries = [(i * 0x10000, 4096) for i in range(count)]
        t = Tree().begin().geometry(2, 2).begin("memory@0")
        t.prop("reg", b"".join(number(a, 2) + number(n, 2) for a, n in entries)).end().finish()
        add(f"banks-{count}", t, result(memory(banks=entries) if count == 16 else None))
    for count in (64, 65):
        entries = [(i * 0x10000, 4096) for i in range(count)]
        t = Tree().begin().finish()
        add(f"header-reservations-{count}", t,
            result(memory((2, 1), reservations=[(*r, 0) for r in entries]) if count == 64 else None),
            reservations=entries)
        t = Tree().begin().geometry(2, 2).begin("reserved-memory").geometry(2, 2).begin("test")
        t.prop("reg", b"".join(number(a, 2) + number(n, 2) for a, n in entries)).end().end().finish()
        add(f"node-reservations-{count}", t,
            result(memory(reservations=[(*r, 1) for r in entries]) if count == 64 else None))
    t = Tree().begin().geometry(2, 2).begin("reserved-memory").geometry(2, 2).begin("test")
    t.prop("reg", number(0, 2) + number(4096, 2)).end().end().finish()
    add("combined-reservation-capacity", t, result(), reservations=[(i * 0x10000, 4096) for i in range(64)])
    t = Tree().begin().geometry(2, 2).begin("reserved-memory").geometry(2, 2).begin("bad")
    t.prop("reg", number(0xffffffffffffffff, 2) + number(2, 2)).end().end().finish()
    add("overflowing-node-reservation", t, result())
    t = Tree().begin().finish()
    add("overflowing-header-reservation", t, result(), reservations=[(0xffffffffffffffff, 1)])
    add("zero-header-reservation", t, result(memory((2, 1))), reservations=[(1, 0)])
    t = Tree().begin().geometry(2, 2)
    pcie(t).finish()
    add("unterminated-reservations", t, result(pci=dma()),
        reservations=[(1, 4096)], terminate_reservations=False)

    # Unknown/nested nodes remain opaque to the supported memory bindings.
    t = Tree().begin().begin("bus").begin("memory@0").prop("reg", b"bad").end().end().finish()
    add("nested-memory-ignored", t, result(memory((2, 1))))
    t = Tree().begin().token(4).prop("opaque", b"\xff\x00\x81").token(4)
    t.begin("child").prop("empty", b"").end().token(4).finish()
    add("nops-and-opaque-values", t, result(memory((2, 1))))
    for depth in (32, 33):
        t = Tree()
        for i in range(depth):
            t.begin("" if i == 0 else "child")
        for _ in range(depth):
            t.end()
        t.token(9)
        add(f"depth-{depth}", t, result(memory((2, 1)) if depth == 32 else None,
                                        walked=depth == 32))

    # Raw PCIe cells are not a policy whitelist or an aperture derivation.
    for payload, scb in (([], None), (DMA, []), (list(range(32)), list(range(8))),
                         (list(range(33)), None), (DMA, list(range(9))),
                         (b"x", None), (DMA, b"x"), (None, None)):
        t = Tree().begin().geometry(2, 2)
        pcie(t, payload, scb).finish()
        valid = isinstance(payload, list) and len(payload) <= 32 and (
            scb is None or isinstance(scb, list) and len(scb) <= 8)
        add(f"dma-capacity-{len(cases)}", t,
            result(memory(), dma(payload, scb or ()) if valid else None))
    t = Tree().begin().geometry(2, 2)
    pcie(t, geometry=(99, 77)).finish()
    add("unsupported-raw-dma-geometry", t, result(memory(), dma(geometry=(99, 2, 77))))
    for compatible, valid in ((b"other\0brcm,bcm2711-pcie\0last\0", True),
                              (b"brcm,bcm2711-pcie-x\0", False),
                              (b"brcm,bcm2711-pcie", False),
                              (b"brcm,bcm2711-pcie\0unfinished", False),
                              (b"", False)):
        t = Tree().begin().geometry(2, 2)
        pcie(t, compatible=compatible).finish()
        add(f"compatible-{len(cases)}", t, result(memory(), dma() if valid else None))
    t = Tree().begin().geometry(1, 1).begin("bus").geometry(2, 1)
    pcie(t).end().finish()
    add("immediate-parent-cells", t, result(memory((1, 1)), dma()))
    t = Tree().begin().geometry(1, 2).begin("bus")
    pcie(t).end().finish()
    add("default-parent-dma-cells", t, result(memory((1, 2)), dma()))
    t = Tree().begin().geometry(1, 2).begin("pcie@7d500000")
    t.prop("compatible", b"brcm,bcm2711-pcie\0").prop("dma-ranges", cells(1)).end().finish()
    add("default-child-dma-cells", t, result(memory((1, 2)), dma([1], geometry=(2, 1, 1))))
    t = Tree().begin().geometry(2, 2)
    pcie(t)
    pcie(t, payload=None).finish()
    add("duplicate-controller-missing-dma", t, result(memory()))
    t = Tree().begin().geometry(2, 2)
    pcie(t)
    pcie(t).finish()
    add("duplicate-controller-valid-dma", t, result(memory()))
    t = Tree().begin().geometry(2, 2)
    pcie(t, payload=None)
    pcie(t).finish()
    add("first-invalid-controller", t, result(memory()))
    t = Tree().begin().geometry(2, 2).begin("pcie@outer").geometry(3, 2)
    t.prop("compatible", b"brcm,bcm2711-pcie\0").prop("dma-ranges", cells(1))
    pcie(t, payload=[2]).end().finish()
    add("nested-controller-ambiguity", t, result(memory()))
    t = Tree().begin().geometry(2, 2)
    pcie(t).begin("unrelated").prop("compatible", b"other\0unfinished").end().finish()
    add("malformed-compatible-after-controller", t, result(memory()))

    # Former early-success cases must fail even after finding valid DMA cells.
    for tail in (cells(0xdeadbeef), b"", cells(2), cells(9), cells(2, 9, 4)):
        t = Tree().begin().geometry(2, 2)
        pcie(t)
        t.data += tail
        add(f"malformed-dma-tail-{len(cases)}", t, result(walked=False))
    for depth in (32, 33):
        t = Tree().begin().geometry(2, 2)
        pcie(t)
        for _ in range(depth - 1):
            t.begin("later")
        for _ in range(depth - 1):
            t.end()
        t.finish()
        add(f"depth-after-controller-{depth}", t,
            result(memory() if depth == 32 else None,
                   dma() if depth == 32 else None, walked=depth == 32))
    t = Tree().begin().geometry(2, 2)
    pcie(t).begin("later").prop("bad-name", word(1)).end().finish()
    start = bytes(t.data).rfind(cells(3, 4, t.names["bad-name"]))
    t.data[start + 8:start + 12] = word(0xffffffff)
    add("bad-name-after-controller", t, result(walked=False))

    malformed = [cells(9), cells(2, 9), cells(4), b"", cells(1) + b"unterminated",
                 cells(1) + b"a\0", cells(1, 0, 9), cells(1, 0, 2, 1, 0, 2, 9),
                 cells(1, 0, 2, 9, 9), cells(1, 0, 2, 9) + b"x",
                 cells(3, 0, 0, 1, 0, 2, 9)]
    for i, data in enumerate(malformed):
        t = Tree();t.data = bytearray(data);t.strings = bytearray(b"name\0")
        add(f"grammar-{i}", t, result(walked=False))
    for field, value in ((4, 0xffffffff), (8, 0xffffffff)):
        t = Tree().begin().prop("name", word(1)).finish()
        t.data[8 + field:12 + field] = word(value)
        add(f"property-field-{field}", t, result(walked=False))
    t = Tree().begin().prop("name", word(1)).finish()
    t.data[16:20] = word(len(t.strings))
    add("property-name-at-string-end", t, result(walked=False))
    t = Tree().begin().prop("name", word(1)).finish()
    t.strings = bytearray(b"name")
    add("unterminated-property-name", t, result(walked=False))
    # Every structure prefix, with consistent outer header bounds.
    for name, complete in (("property", t), ("combined", representative)):
        for length in range(len(complete.data)):
            partial = copy.deepcopy(complete);partial.data = partial.data[:length]
            add(f"structure-prefix-{name}-{length}", partial, result(walked=False))
    # Every truncation of a complete boot blob, including before its header.
    for length in range(len(reference)):
        add(f"blob-prefix-{length}", reference[:length],
            result(initialized=length >= 40, relocated=False))

    for offset, value, valid in ((0, 0, False), (4, 39, False),
                                 (4, 0x01000001, False), (8, 0xffffffff, False),
                                 (12, 0xffffffff, False), (16, 0xffffffff, False),
                                 (20, 16, False), (20, 18, True), (24, 18, False),
                                 (32, 0xffffffff, False), (36, 0xffffffff, False)):
        changed = bytearray(reference);changed[offset:offset + 4] = word(value)
        add(f"header-{offset}-{value}", changed, golden if valid else
            result(initialized=False, relocated=False))
    for size in (128 * 1024, 128 * 1024 + 1, 0x01000000):
        padded = bytearray(reference)
        if size <= 128 * 1024 + 1:
            padded += b"\0" * (size - len(padded))
        padded[4:8] = word(size)
        add(f"storage-capacity-{size}", padded, golden if size == 128 * 1024 else
            result(relocated=False))
    t = Tree().begin().finish()
    add("empty-strings-block", t, result(memory((2, 1))))
    return cases


def main():
    cc = shlex.split(os.environ.get("CC", "cc"))
    flags = ["-std=gnu17", "-O2", "-g", "-Wall", "-Wextra", "-Werror", "-Isrc"]
    flags += shlex.split(os.environ.get("FDT_TEST_FLAGS", ""))
    with tempfile.TemporaryDirectory(prefix="orgos-fdt-") as directory:
        work = Path(directory)
        executable = work / "fdt-check"
        subprocess.run(cc + flags + ["tools/fdt_test.c", "-o", str(executable)], check=True)
        cases = fixtures()
        paths = []
        for i, (_, blob, _) in enumerate(cases):
            path = work / f"{i}.dtb";path.write_bytes(blob);paths.append(str(path))
        completed = subprocess.run([str(executable)] + paths, capture_output=True, text=True)
        assert completed.returncode == 0, completed.stderr
        reports = completed.stdout.splitlines()
        assert len(reports) == len(cases), completed.stdout
        for (name, _, expected), report in zip(cases, reports):
            actual = json.loads(report)
            assert actual == expected, (name, expected, actual)
        print(f"FDT: PASS ({len(cases)} production parser/relocation fixtures, guarded outputs, owned-copy reads)")
        print("Physical aliases modeled; pre-clear assembly, target RAM access and hardware DMA remain unverified.")


if __name__ == "__main__":
    main()
