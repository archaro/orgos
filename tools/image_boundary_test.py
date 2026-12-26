#!/usr/bin/env python3
"""Check linked image selection, isolation and privileged UART ownership."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
sys.dont_write_bytecode = True
from user_image import Elf

cross=os.environ.get('CROSS','aarch64-linux-gnu-')
for environment in ('production','development'):
  for app in ('diagnostic','console'):
    build=Path('obj')/('development/'+app if environment=='development' else app)
    elf=build/'kernel8.elf'
    image_elf=Elf(elf,2)
    symbols={name:value[0] for name,value in image_elf.symbols.items()}
    assert symbols['__image_phys_start']==0x80000
    assert symbols['__image_phys_end']<=0x1000000
    assert symbols['__stack_top']-symbols['__stack_bottom']==16384
    assert symbols['__el0_text_end']-symbols['__el0_text_start']==4096
    assert symbols['__app_data1_end']-symbols['__app_data1_start']==16384
    assert 'el0_kernel_context_return' in symbols
    assert 'syscall_resume' in symbols and 'usb_service' in symbols
    command=json.loads((build/'commands/kernel-link').read_text())['command']
    objects=[x for x in command if x.endswith('.o')]
    assert objects
    assert str(build/'kernel/usb_lifecycle.o') in objects
    assert str(build/'kernel/xhci_completion.o') in objects
    for owner in ('device','control','bulk_in','bulk_out','hub'):
      assert str(build/('kernel/xhci_'+owner+'.o')) in objects
    completion_dependencies=subprocess.check_output(
        [cross+'nm','-u',str(build/'kernel/xhci_completion.o')],text=True)
    assert not re.search(r'\b(cache_|dma_|mmio_|kernel_device_pointer|'
                         r'xhci_(read|write|probe))',completion_dependencies)
    user_storage=subprocess.check_output(
        [cross+'nm',str(build/'kernel/user_space.o')],text=True)
    static_storage=re.findall(r'\b[bd] (pages|spaces|refs|descriptions)$',
        user_storage,re.MULTILINE)
    assert bool(static_storage)==(environment=='development'), (build,static_storage)
    if environment=='production':
      assert not any('/development/' in obj for obj in objects)
      assert symbols['__el0_content_end']==symbols['__el0_text_start']
      forbidden=[n for n in symbols if re.search(
        r'(^development_|_selftest$|^el0_test_|^el0_context_diag_|'
        r'^el0_context_create_(watchdog|console_fault|console_completion)_fixture$|'
        r'^console_completion_fixture$|^el0_context_create_diagnostic$|'
        r'^ipc_client_|^syscall_diag_|^ipc_diag_|'
        r'^in_stress|^foreground_timing_|^usb_midi_in_stress_|'
        r'^usb_dma_diag_|^usb_device_quiesce_(development|dma_diagnostic)$|'
        r'^usb_midi_rx_owns_generation$|'
        r'^xhci_dma_diag_(start|service|get|released)$|'
        r'^gic_pcie_msi_test_trigger$)',n)]
      assert not forbidden,forbidden
      image=(build/'kernel8.img').read_bytes()
      for text in (b'Trusted development procedure:',b'Raw IN stress ARMED',
                   b'USB-MIDI ring-wrap stress test',
                   b'IPC transport test:',b'Foreground timing frozen;'):
        assert text not in image,text
    else:
      assert any('/development/' in obj for obj in objects)
      for name in ('development_prepare','development_step','xhci_route_fault_selftest',
                   'usb_midi_rx_owns_generation',
                   'midi_input_backpressure_selftest','usb_midi_in_stress_service',
                   'application_mapping_test','el0_context_create_watchdog_fixture'):
        assert name in symbols,name
      assert symbols['__el0_content_end']>symbols['__el0_text_start']
    application_symbols = {'console_command_dispatch', 'console_editor_feed'}
    assert not application_symbols.intersection(image_elf.symbols), build
    payload_start = image_elf.symbol('__app_payload_start')
    payload_end = image_elf.symbol('__app_payload_end')
    ro = image_elf.named['.rodata']
    lo, hi = payload_start-ro[3], payload_end-ro[3]
    assert 0 <= lo <= hi <= ro[5]
    contents = image_elf.contents(ro)
    assert contents[lo:hi] == (build/'userspace/application.bin').read_bytes()
    privileged = contents[:lo]+contents[hi:]
    for name, section in image_elf.named.items():
      if section[2] & 2 and section[1] != 8 and name != '.rodata':
        privileged += image_elf.contents(section)
    assert b'OrgOS> ' not in privileged, build
    # Inspect actual call targets: receive consumption belongs to the IPC
    # handler only. Terminal transitions use bounded discard, never DR/read.
    disassembly = subprocess.check_output(
        [cross+'objdump','-d',str(elf)],text=True)
    function = ''
    readers = set()
    for line in disassembly.splitlines():
      label = re.match(r'^[0-9a-f]+ <([^>]+)>:',line)
      if label: function = label[1]
      if re.search(r'\bbl\s+[^<]*<uart_try_getc>',line): readers.add(function)
    assert readers == {'ipc_console'}, (build,readers)
    for name in ('console_putc','console_printf','console_session_step',
                 'terminal_step','uart_handle_irq','ipc_console','exception_panic'):
      assert name in image_elf.symbols, (build,name)
    if app == 'console':
      application = Elf(build/'userspace/application.elf',2)
      for name in ('console_command_dispatch','console_editor_feed'):
        assert name in application.symbols,name
      assert b'OrgOS> ' in contents[lo:hi]
    print(environment,app,':',len(objects),'objects, image',
          (build/'kernel8.img').stat().st_size,'bytes, reserved end',
          hex(symbols['__image_phys_end']),'margin',
          hex(0x1000000-symbols['__image_phys_end']),
          '; EL0 payload/presentation, UART ownership PASS')
for app in ('diagnostic','console'):
  assert (Path('obj')/app/'userspace/application.bin').read_bytes() == \
      (Path('obj/development')/app/'userspace/application.bin').read_bytes()
print('Image selection, diagnostic isolation, privilege boundaries and bounds PASS')
print('No target execution, DMA integrity or MIDI performance result is inferred.')
