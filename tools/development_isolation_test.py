#!/usr/bin/env python3
"""Inspect actual source selections and linked images; no hardware claims."""
import json
import os
from pathlib import Path
import re
import subprocess

cross=os.environ.get('CROSS','aarch64-linux-gnu-')
for environment in ('production','development'):
  for app in ('diagnostic','console'):
    build=Path('obj')/('development/'+app if environment=='development' else app)
    elf=build/'kernel8.elf'
    output=subprocess.check_output([cross+'nm','-n',str(elf)],text=True)
    symbols={}
    for line in output.splitlines():
      fields=line.split()
      if len(fields)==3: symbols[fields[2]]=int(fields[0],16)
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
    old_frontends={'cmd_pci','cmd_dma','cmd_usb','cmd_page','cmd_el0','cmd_usermem',
       'cmd_syscall','cmd_ipc','cmd_watchdog','console_midi_command','cmd_midi_port'}
    assert not old_frontends.intersection(symbols)
    if environment=='production':
      assert not any('/development/' in obj for obj in objects)
      assert symbols['__el0_content_end']==symbols['__el0_text_start']
      forbidden=[n for n in symbols if re.search(
        r'(^development_|_selftest$|^el0_test_|^el0_context_diag_|'
        r'^el0_context_start_(watchdog|console_fault|console_completion)_fixture$|'
        r'^console_completion_fixture$|^el0_context_start$|'
        r'^ipc_client_|^syscall_diag_|^ipc_diag_|^dma_diagnostic|'
        r'^in_stress|^foreground_timing_|^usb_midi_in_stress_|'
        r'^usb_dma_diag_|^usb_device_quiesce_(development|dma_diagnostic)$|'
        r'^usb_midi_rx_owns_generation$|'
        r'^xhci_dma_diag_(start|service|get|released)$|'
        r'^gic_pcie_msi_test_trigger$)',n)]
      assert not forbidden,forbidden
      image=(build/'kernel8.img').read_bytes()
      for text in (b'Trusted development procedure:',b'Raw IN stress ARMED',
                   b'USB-MIDI ring-wrap stress test',b'Usage: usb test [ep0match',
                   b'IPC transport test:',b'Foreground timing frozen;'):
        assert text not in image,text
    else:
      assert any('/development/' in obj for obj in objects)
      for name in ('development_prepare','development_step','xhci_route_fault_selftest',
                   'usb_midi_rx_owns_generation',
                   'midi_input_backpressure_selftest','usb_midi_in_stress_service',
                   'application_mapping_test','el0_context_start_watchdog_fixture'):
        assert name in symbols,name
      assert symbols['__el0_content_end']>symbols['__el0_text_start']
    for removed in ('usb_change_read', 'usb_change_get_stats', 'usb_midi_rx_read',
                    'usb_midi_rx_start_generation', 'device_addressed',
                    'midi_input_read', 'midi_input_start_generation',
                    'midi_input_stop_generation', 'midi_output_stop_generation',
                    'midi_output_sysex_begin', 'midi_output_sysex_write',
                    'midi_output_sysex_end', 'midi_output_sysex_cancel',
                    'midi_ports_resolve'):
      assert removed not in symbols,removed
    print(environment,app,':',len(objects),'objects, image',
          (build/'kernel8.img').stat().st_size,'bytes, reserved end',
          hex(symbols['__image_phys_end']),'margin',
          hex(0x1000000-symbols['__image_phys_end']),'PASS')
for app in ('diagnostic','console'):
  assert (Path('obj')/app/'userspace/application.bin').read_bytes() == \
      (Path('obj/development')/app/'userspace/application.bin').read_bytes()
for file in Path('src/development').glob('*.c'):
  assert 'console_arg_' not in file.read_text(),file
subprocess.run(['python3','tools/interpreter_absence_test.py'],check=True)
print('Source/frontend/symbol/string isolation and static bounds PASS')
print('No target execution, DMA integrity or MIDI performance result is inferred.')
