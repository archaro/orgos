#!/usr/bin/env python3
"""Reject deliberately malformed copies of the *actual* linked artifact."""
import argparse
import importlib.util
import struct
import sys
import subprocess
from pathlib import Path

sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location(
    'check_kernel', Path(__file__).resolve().parents[1]/'tools/check_kernel.py')
k = importlib.util.module_from_spec(spec)
spec.loader.exec_module(k)
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('elf', type=Path)
parser.add_argument('binary', type=Path)
parser.add_argument('--cross', default='aarch64-linux-gnu-')
a = parser.parse_args()
data, raw = a.elf.read_bytes(), a.binary.read_bytes()
dis = subprocess.check_output([a.cross+'objdump', '-d', str(a.elf)], text=True)
e = k.audit(data, raw, dis)
cases = 0


def rejected(label, modified=data, binary=raw, assembly=dis):
    global cases
    try:
        k.audit(modified, binary, assembly)
    except (ValueError, KeyError, struct.error):
        cases += 1
        return
    raise AssertionError('accepted '+label)


def changed(offset, fmt, value):
    b = bytearray(data)
    struct.pack_into(fmt, b, offset, value)
    return b


rejected('firmware entry', changed(24, '<Q', 0x80004))
for index, program in enumerate(e.programs):
    rejected('LOAD LMA', changed(e.phoff+index*e.phsize+24, '<Q',
                               program[4]+4096))
    rejected('LOAD writable executable', changed(e.phoff+index*e.phsize+4,
                                               '<I', 7))
for name in ('.text', '.rodata', '.data', '.bss', '.stack', '.user_stacks'):
    s = e.sections[name]
    rejected('low ordinary '+name,
             changed(e.shoff+s['index']*e.shsize+16, '<Q', s['va']-k.BASE))
rejected('high function changed to low', changed(
    e.symbol_offsets['main']+8, '<Q', e.symbol('main')-k.BASE))
rejected('low physical stack contract', changed(
    e.symbol_offsets['__stack_top_phys']+8, '<Q', 0x123000))
rejected('bad VBAR alignment', changed(
    e.symbol_offsets['exception_vectors']+8, '<Q', e.symbol('exception_vectors')+4))
commands = e.symbols['commands']; s = e.section_list[commands[3]]
offset = s['offset']+commands[0]-s['va']+8
rejected('initialized low command handler', changed(offset, '<Q', 0x90000))
b = bytearray(raw); b[4096] = 0x55
rejected('nonzero bootstrap NOLOAD gap', binary=b)
b = bytearray(raw); b[-1] ^= 0x80
rejected('initialized payload corruption', binary=b)
rejected('VMA-derived image gap', binary=raw+bytes(4096))
rejected('low C bootstrap call', assembly=dis.replace('br\tx16', 'blr\tx16', 1))
rejected('wrong TTBR0 retirement', assembly=dis.replace('msr\tttbr0_el1, x2',
                                                      'msr\tttbr1_el1, x2'))
rejected('handoff retains low stack', assembly=dis.replace('mov\tsp, x0',
                                                         'mov\tx3, x0'))
rejected('handoff retains old frame pointer', assembly=dis.replace(
    'mov\tx29, xzr', 'mov\tx29, x0'))
rejected('wrong bootstrap permission literal', changed(
    e.sections['.bootstrap']['offset']+
    e.payload('.bootstrap').index(struct.pack('<Q', 0x004000000008078b)),
    '<Q', 0x004000000008070b), binary=None)
# Objdump uses tabs; ensure the mutation actually changes its input.
assert 'br\tx16' in dis and 'msr\tttbr0_el1, x2' in dis
print(f'Whole-kernel artifact rejection tests: PASS ({cases} mutations)')
