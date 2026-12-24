#!/usr/bin/env python3
"""Prove frontend deletion in sources, actual link inputs and ELF regions."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
sys.dont_write_bytecode = True
from user_image import Elf

cross = os.environ.get('CROSS', 'aarch64-linux-gnu-')
removed = ('console.c', 'console.h', 'console_args.h', 'console_commands.h',
           'console_terminal.c', 'console_el0_context.c')
for name in removed:
  assert not (Path('src')/name).exists(), name
for file in Path('src').rglob('*'):
  if file.suffix not in ('.c', '.h', '.S'): continue
  text = file.read_text()
  assert not re.search(r'\bconsole_(arg_|command_|editor_|start\b|poll\b|recovery_|session_launch\b)', text), file
forbidden = re.compile(r'^(cmd_|console_(arg_|command_|editor_|line|length|last_was_cr|'
    r'guard_|terminal_transitions|start$|poll$|recovery_|session_launch$)|'
    r'development_blocks_recovery$|terminal_kernel_input_allowed$|commands$)')
markers = (b'OrgOS> ', b'Console ready.', b'Available commands:',
    b'Terminal returned to EL1.', b'Press Enter for recovery.',
    b'Recovery operation refused:', b'Usage: terminal console',
    b'Recovery: el0ctx', b'temporary recovery available.')
for environment in ('production', 'development'):
  for app in ('diagnostic', 'console'):
    build = Path('obj')/('development/'+app if environment=='development' else app)
    elf = Elf(build/'kernel8.elf', 2)
    bad = [name for name in elf.symbols if forbidden.search(name)]
    assert not bad, bad
    command = json.loads((build/'commands/kernel-link').read_text())['command']
    objects = [Path(x) for x in command if x.endswith('.o')]
    for obj in objects:
      assert obj.name not in ('console.o','console_terminal.o','console_el0_context.o'), obj
    payload_start, payload_end = elf.symbol('__app_payload_start'), elf.symbol('__app_payload_end')
    ro = elf.named['.rodata']
    lo, hi = payload_start-ro[3], payload_end-ro[3]
    assert 0 <= lo <= hi <= ro[5]
    contents = elf.contents(ro)
    assert contents[lo:hi] == (build/'userspace/application.bin').read_bytes()
    privileged = contents[:lo]+contents[hi:]
    for name, section in elf.named.items():
      if section[2] & 2 and section[1] != 8 and name != '.rodata':
        privileged += elf.contents(section)
    for marker in markers: assert marker not in privileged, (build, marker)
    # Inspect actual call targets: receive consumption belongs to the IPC
    # handler only. Terminal transitions use bounded discard, never DR/read.
    disassembly = subprocess.check_output([cross+'objdump','-d',str(build/'kernel8.elf')],text=True)
    function = ''
    readers = set()
    for line in disassembly.splitlines():
      label = re.match(r'^[0-9a-f]+ <([^>]+)>:',line)
      if label: function = label[1]
      if re.search(r'\bbl\s+[^<]*<uart_try_getc>',line): readers.add(function)
    assert readers == {'ipc_console'}, (build,readers)
    for name in ('console_putc','console_printf','console_session_step',
                 'terminal_step','uart_handle_irq','ipc_console','exception_panic'):
      assert name in elf.symbols, (build,name)
    if app == 'console':
      application = Elf(build/'userspace/application.elf',2) if (build/'userspace/application.elf').exists() else Elf(build/'userspace/application.unchecked.elf',2)
      for name in ('console_command_dispatch','console_editor_feed'):
        assert name in application.symbols,name
      assert b'OrgOS> ' in contents[lo:hi]
    print(environment, app, ': source/link/symbol/section/string/disassembly absence PASS;',
          'EL0 payload separately accounted, raw RX callers', sorted(readers))
print('Trusted output, terminal, supervision and fixed diagnostics remain; no target execution inferred.')
