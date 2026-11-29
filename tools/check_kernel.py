#!/usr/bin/env python3
"""Deterministic ELF64/AArch64 and firmware-image contracts for H2.6f9.

Uses only Python's standard library and the selected cross objdump. No
code is executed from the inspected image. Import audit for mutation tests.
"""
import argparse
import re
import struct
import subprocess
from pathlib import Path

BASE = 0xffffff8000000000
START = 0x80000


def require(condition, message):
    if not condition:
        raise ValueError(message)


class Elf:
    def __init__(self, data):
        self.data = data
        require(data[:7] == b'\x7fELF\x02\x01\x01', 'ELF64 little endian')
        h = struct.unpack_from('<HHIQQQIHHHHHH', data, 16)
        kind, machine, _, self.entry, ph, sh, _, _, ps, pn, ss, sn, names = h
        require(kind == 2 and machine == 183, 'static AArch64 executable')
        self.phoff, self.shoff = ph, sh
        self.phsize, self.shsize = ps, ss
        self.programs = [struct.unpack_from('<IIQQQQQQ', data, ph+i*ps)
                         for i in range(pn)]
        raw = [struct.unpack_from('<IIQQQQIIQQ', data, sh+i*ss)
               for i in range(sn)]
        table = raw[names]
        strings = data[table[4]:table[4]+table[5]]
        self.sections = {}
        self.section_list = []
        for index, s in enumerate(raw):
            name = strings[s[0]:].split(b'\0', 1)[0].decode()
            d = dict(index=index, type=s[1], flags=s[2], va=s[3],
                     offset=s[4], size=s[5], link=s[6], align=s[8], ent=s[9])
            self.sections[name] = d
            self.section_list.append(d)
        self.symbols = {}
        self.symbol_offsets = {}
        for s in self.section_list:
            if s['type'] != 2:
                continue
            st = self.section_list[s['link']]
            strings = data[st['offset']:st['offset']+st['size']]
            for offset in range(s['offset'], s['offset']+s['size'], 24):
                n, info, _, index, value, size = struct.unpack_from(
                    '<IBBHQQ', data, offset)
                name = strings[n:].split(b'\0', 1)[0].decode()
                if name:
                    self.symbols[name] = (value, size, info & 15, index)
                    self.symbol_offsets[name] = offset

    def symbol(self, name):
        require(name in self.symbols, 'missing symbol '+name)
        return self.symbols[name][0]

    def payload(self, name):
        s = self.sections[name]
        return self.data[s['offset']:s['offset']+s['size']]


def audit(data, binary=None, disassembly=None):
    e = Elf(data)
    require(e.entry == START and e.symbol('_start') == START, 'firmware entry')
    expected = {'.bootstrap': (1, 6, False), '.boot_tables': (8, 3, False),
                '.el0_text': (1, 6, False), '.text': (1, 6, True),
                '.rodata': (1, 2, True), '.data': (1, 3, True),
                '.bss': (8, 3, True), '.stack': (8, 3, True),
                '.user_stacks': (8, 3, True)}
    allocated = {n for n, s in e.sections.items() if s['flags'] & 2}
    require(allocated == set(expected), 'unexpected runtime sections')
    for name, (kind, flags, high) in expected.items():
        s = e.sections[name]
        require(s['type'] == kind and s['flags'] == flags, name+' permissions')
        require(s['size'] > 0 and s['align'] >= 4096 and
                not (s['va'] | s['size']) & 4095, name+' page alignment')
        require((BASE <= s['va'] < BASE+0x200000) if high else
                (START <= s['va'] < 0x200000), name+' canonical VMA')
    require(e.sections['.bootstrap']['va'] == START and
            e.sections['.bootstrap']['size'] == 4096, 'bootstrap page')
    require(e.sections['.boot_tables']['va'] == START+4096 and
            e.sections['.boot_tables']['size'] == 14*4096, 'bootstrap tables')
    require(e.sections['.el0_text']['size'] == 4096, 'user code page')
    require(e.sections['.stack']['size'] == 16384 and
            e.sections['.user_stacks']['size'] == 8192, 'stack reservations')
    loads = [p for p in e.programs if p[0] == 1]
    require(len(loads) == len(e.programs) == 6, 'six static LOAD segments')
    require([p[3] for p in loads] == sorted(p[3] for p in loads), 'LOAD order')
    extents = []
    for _, flags, offset, va, pa, files, memory, align in loads:
        require(files <= memory and memory > 0 and offset+files <= len(data),
                'LOAD file/memory extent')
        require(flags in (4, 5, 6), 'LOAD W^X')
        require(align >= 4096 and not align & (align-1) and
                (va-offset) % align == 0 and (pa-offset) % align == 0,
                'LOAD alignment')
        require(START <= pa < pa+memory <= 0x200000, 'physical LOAD bounds')
        require(va == pa or va == BASE+pa, 'VMA/LMA relationship')
        extents.append((pa, pa+memory))
    extents.sort()
    require(all(a[1] <= b[0] for a, b in zip(extents, extents[1:])),
            'overlapping physical LOADs')
    require(extents[0][0] == START and
            extents[-1][1] == e.symbol('__image_phys_end'), 'image bounds')
    require(e.symbol('__image_phys_start') == START, 'image physical start')
    # Each allocated section belongs to exactly one segment with matching
    # permissions, file offset, and physical extent (including NOLOAD).
    physical = {}
    for name, s in e.sections.items():
        if name not in expected:
            require(s['type'] not in (4, 9) or not s['size'], 'relocations')
            require(name not in ('.dynamic', '.dynsym', '.got', '.got.plt',
                                 '.plt', '.interp'), 'dynamic dependency')
            continue
        owners = [p for p in loads if p[3] <= s['va'] and
                  s['va']+s['size'] <= p[3]+p[6]]
        require(len(owners) == 1, name+' LOAD ownership')
        p = owners[0]
        pa = p[4]+s['va']-p[3]
        physical[name] = pa
        require(pa == s['va']-(BASE if expected[name][2] else 0),
                name+' physical mapping')
        require(p[1] == (5 if s['flags'] & 4 else
                        6 if s['flags'] & 1 else 4), name+' LOAD permissions')
        if s['type'] != 8:
            require(s['offset'] == p[2]+s['va']-p[3] and
                    s['offset']+s['size'] <= p[2]+p[5], name+' file offset')
    for name, (value, size, kind, index) in e.symbols.items():
        require(index != 0 or value != 0 or name.startswith('$'),
                'undefined symbol '+name)
        if kind in (1, 2) and index < len(e.section_list):
            s = e.section_list[index]
            if s['flags'] & 2:
                user = s is e.sections['.el0_text']
                if user and kind == 2:
                    require(name in ('el0_context_program', 'el0_test_entry'),
                            'unexpected low user function '+name)
                require(value >= BASE or user or
                        (kind == 2 and name == '_start'), 'low runtime '+name)
                require(s['va'] <= value <= value+size <= s['va']+s['size'],
                        'symbol extent '+name)
    pairs = [('__bss_phys_start', '__bss_start'),
             ('__bss_phys_end', '__bss_end'),
             ('__stack_top_phys', '__stack_top'),
             ('__fdt_pointer_phys', 'firmware_fdt_address'),
             ('__idle_root_phys', 'kernel_idle_root'),
             ('__kernel_canary_phys', 'el0_test_kernel_canary')]
    for pa, va in pairs:
        require(e.symbol(va)-BASE == e.symbol(pa), pa+' explicit PA')
    require(e.symbol('__boot_upper_phys') == e.symbol('boot_upper'),
            'bootstrap root PA')
    vector = e.symbol('exception_vectors')
    require(vector >= BASE and not vector & 2047 and
            e.symbol('exception_vector_table_end')-vector == 2048,
            'vector geometry')
    require(e.symbol('__el0_stack_top') == e.symbol('__el0_stack1_bottom') and
            e.symbol('__el0_stack_top')-e.symbol('__el0_stack_bottom') == 4096 and
            e.symbol('__el0_stack1_top')-e.symbol('__el0_stack1_bottom') == 4096,
            'isolated user stack backing')
    for name, expected_value in (('el0_test_kernel_canary',
                                   0x13579bdf2468ace0),
                                  ('el0_test_code_canary',
                                   0xfedcba9876543210)):
        va, _, _, index = e.symbols[name]
        section = e.section_list[index]
        offset = section['offset']+va-section['va']
        require(struct.unpack_from('<Q', data, offset)[0] == expected_value,
                'initialized canary '+name)
    # Initialized console table must contain real high function/data pointers.
    address, size, _, index = e.symbols['commands']
    s = e.section_list[index]
    off = s['offset']+address-s['va']
    require(size >= 48 and size % 24 == 0, 'command table shape')
    commands = list(struct.iter_unpack('<QQQ', data[off:off+size]))
    require(commands[-1] == (0, 0, 0), 'command table sentinel')
    text = e.sections['.text']; ro = e.sections['.rodata']
    for name, handler, description in commands[:-1]:
        require(ro['va'] <= name < ro['va']+ro['size'] and
                ro['va'] <= description < ro['va']+ro['size'] and
                text['va'] <= handler < text['va']+text['size'],
                'initialized high command pointers')
    if binary is not None:
        end = max(physical[n]+s['size'] for n, s in e.sections.items()
                  if n in expected and s['type'] != 8)
        require(len(binary) == end-START, 'raw image physical span')
        reference = bytearray(end-START)
        for name, pa in physical.items():
            if e.sections[name]['type'] != 8:
                payload = e.payload(name)
                reference[pa-START:pa-START+len(payload)] = payload
        require(binary == reference, 'raw payload/initialized data/zero gaps')
    if disassembly is not None:
        instructions = []
        for line in disassembly.splitlines():
            m = re.match(r'\s*([0-9a-f]+):\s+[0-9a-f]{8}\s+(\S+)\s*(.*)', line)
            if m:
                instructions.append((int(m[1], 16), m[2], m[3]))
        boot = [(op, arg) for pc, op, arg in instructions if START <= pc < START+4096]
        require(boot and not any(op in ('bl', 'blr', 'ret') for op, _ in boot),
                'bootstrap has no C call/return')
        require(('br', 'x16') in boot and any(op == 'eret' for op, _ in boot),
                'one-way bootstrap entry')
        end = boot.index(('br', 'x16'))
        tail = boot[end-9:end+1]
        require([op for op, _ in tail] ==
                ['ldr', 'mov', 'ldr', 'msr', 'ldr', 'ldr',
                 'mov', 'mov', 'isb', 'br'] and
                tail[1][1] == 'sp, x0' and
                tail[3][1].lower() == 'vbar_el1, x0' and
                tail[6][1] == 'x29, xzr' and tail[7][1] == 'x30, xzr',
                'fresh high SP/VBAR and cleared FP/LR handoff')
        payload = e.payload('.bootstrap')
        for index, register, symbol in (
                (0, 'x0', '__stack_top'), (2, 'x0', 'exception_vectors'),
                (4, 'x2', '__idle_root_phys'), (5, 'x16', 'kernel_entry')):
            match = re.match(register+r', ([0-9a-f]+) <', tail[index][1])
            require(match is not None, 'handoff literal load')
            offset = int(match[1], 16)-START
            require(struct.unpack_from('<Q', payload, offset)[0] ==
                    e.symbol(symbol), 'handoff target '+symbol)
        for literal in (0xff4400, 0x1b519351c, 0x81005,
                        0x004000000008078b, 0x004000000000078b,
                        0x006000000000078b, 0x006000000000070b,
                        0x0060000000000709, 0x0060000000000401):
            require(struct.pack('<Q', literal) in payload,
                    'bootstrap geometry/permission literal')
        require(any(op == 'mrs' and 'id_aa64mmfr0_el1' in arg.lower()
                    for op, arg in boot), 'granule/physical-width preflight')
        for register in ('ttbr0_el1', 'ttbr1_el1', 'tcr_el1', 'mair_el1',
                         'vbar_el1', 'sctlr_el1'):
            require(any(op == 'msr' and arg.lower().startswith(register+',')
                        for op, arg in boot), 'bootstrap '+register)
        entry = e.symbol('kernel_entry')
        early = [(op, arg.lower()) for pc, op, arg in instructions
                 if entry <= pc < entry+e.symbols['kernel_entry'][1]]
        require([op for op, _ in early] ==
                ['dsb', 'msr', 'isb', 'tlbi', 'dsb', 'isb', 'b'] and
                early[1][1] == 'ttbr0_el1, x2' and
                early[3][1] == 'vmalle1' and '<main>' in early[-1][1],
                'retire bootstrap root before C')
        regions = [(s['va'], s['va']+s['size']) for n, s in e.sections.items()
                   if n in ('.bootstrap', '.el0_text', '.text')]
        for pc, op, arg in instructions:
            if op in ('b', 'bl', 'cbz', 'cbnz', 'tbz', 'tbnz') or op.startswith('b.'):
                target = re.search(r'(?:^|,\s*)([0-9a-f]+)\s+<', arg)
                require(target is not None, 'unresolved direct branch')
                to = int(target[1], 16)
                require(any(a <= pc < b and a <= to < b for a, b in regions),
                        'cross-region direct branch')
        vector_end = e.symbol('exception_vector_code_end')
        vector_instructions = [(op, arg) for pc, op, arg in instructions
                               if vector <= pc < vector_end]
        calls = [re.search(r'<([^>]+)>', arg)[1]
                 for op, arg in vector_instructions if op == 'bl']
        require(calls == ['exception_panic', 'exception_sync_entry',
                          'exception_irq_entry', 'exception_dispatch',
                          'exception_irq_entry'] and
                not any(op in ('br', 'blr', 'ret')
                        for op, _ in vector_instructions) and
                sum(op == 'eret' for op, _ in vector_instructions) == 1,
                'direct high vector handlers and common ERET')
        # Bootstrap literals retain exact low PA or high VA meanings.
        payload = e.payload('.bootstrap')
        for name in ('__stack_top', 'exception_vectors', 'kernel_entry',
                     '__idle_root_phys', '__fdt_pointer_phys',
                     '__bss_phys_start', '__bss_phys_end'):
            require(struct.pack('<Q', e.symbol(name)) in payload,
                    'bootstrap literal '+name)
    return e


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', type=Path)
    parser.add_argument('--binary', type=Path)
    parser.add_argument('--cross', default='aarch64-linux-gnu-')
    args = parser.parse_args()
    try:
        dis = subprocess.check_output([args.cross+'objdump', '-d', str(args.elf)],
                                      text=True)
        audit(args.elf.read_bytes(), args.binary.read_bytes()
              if args.binary else None, dis)
    except (ValueError, KeyError, struct.error) as error:
        parser.exit(1, 'Kernel image audit: FAIL: '+str(error)+'\n')
    print('Whole higher-half kernel ELF/image audit: PASS')


if __name__ == '__main__':
    main()
