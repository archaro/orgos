#!/usr/bin/env python3
"""Exercise production FDT traversal/relocation with modeled physical aliases."""
import json
from pathlib import Path
import struct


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


def check(executable, work):
    import subprocess
    tree = Tree().begin().geometry(2, 2)
    banks = [(0, 0x40000000), (0x100000000, 0x40000000)]
    tree.begin("memory@0").prop("reg", b"".join(
        number(a, 2) + number(n, 2) for a, n in banks)).end()
    pcie(tree).finish()
    blob = tree.blob()
    malformed = bytearray(blob)
    malformed[0:4] = word(0)
    cases = [
        (blob, result(memory((2, 2), banks), dma())),
        (bytes(malformed), result(initialized=False, relocated=False)),
        (blob[:20], result(initialized=False, relocated=False)),
    ]
    paths = []
    for index, (data, _) in enumerate(cases):
        path = work / (str(index) + ".dtb")
        path.write_bytes(data)
        paths.append(str(path))
    run = subprocess.run([str(executable), *paths], check=True,
                         capture_output=True, text=True)
    assert [json.loads(line) for line in run.stdout.splitlines()] == [
        expected for _, expected in cases]
    print("FDT parsing, relocation and malformed input PASS", flush=True)
