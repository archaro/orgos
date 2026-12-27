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
from application_catalogue import sources

cross=os.environ.get('CROSS','aarch64-linux-gnu-')
for environment in ('production','development'):
  for app in ('console','diagnostic','both'):
    boot='none' if app=='diagnostic' else 'console'
    build=Path('obj')/environment/(app+'-'+boot)
    sources(build)
    members=json.loads((build/'configuration.json').read_text())['members']
    elf=build/'kernel8.elf'
    image_elf=Elf(elf,2)
    symbols={name:value[0] for name,value in image_elf.symbols.items()}
    assert symbols['__image_phys_start']==0x80000
    assert symbols['__image_phys_end']<=0x1000000
    assert symbols['__stack_top']-symbols['__stack_bottom']==16384
    assert symbols['__el0_text_end']-symbols['__el0_text_start']==4096
    assert '.user_stacks' not in image_elf.named and '.user_data' not in image_elf.named
    assert symbols['__kernel_end']==symbols['__stack_top']
    assert symbols['__image_phys_end']==symbols['__stack_top']-0xffffff8000000000
    assert max(p[4]+p[6] for p in image_elf.segments if p[0]==1)==symbols['__image_phys_end']
    expected_data=(symbols['__rodata_content_end']-symbols['__rodata_start']-
        symbols['__applications_payload_bytes']+symbols['__applications_constants_bytes']+
        symbols['__applications_template_bytes']+symbols['__data_content_end']-
        symbols['__data_start']+symbols['__bss_content_end']-symbols['__bss_start']+
        image_elf.named['.boot_tables'][5]+image_elf.named['.stack'][5])
    assert symbols['__kernel_data_bytes']==expected_data
    assert symbols['__kernel_code_bytes']+expected_data<=symbols['__image_phys_end']-0x80000
    assert 'el0_kernel_context_return' in symbols
    for retired in ('user_space_static','user_space_reservations_valid',
                    'mmu_activate_address_space','user_space_borrow_valid',
                    'user_space_factory_owned','mmu_register_user_space',
                    'mmu_unregister_user_space'):
      assert retired not in symbols
    assert 'mmu_activate_process_space' in symbols and 'mmu_activate_borrowed_space' in symbols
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
    for retired in ('user_space','user_space_registry','midi_port_io',
                    'memory_observation_authority','usb_policy_authority',
                    'midi_policy_authority','midi_provision_authority'):
      assert str(build/('kernel/'+retired+'.o')) not in objects
    user_storage=subprocess.check_output(
        [cross+'nm',str(build/'kernel/user_space_factory.o')],text=True)
    static_storage=re.findall(r'\b[bd] (pages|spaces|refs|descriptions)$',
        user_storage,re.MULTILINE)
    assert not static_storage, (build,static_storage)
    if environment=='production':
      assert not any('/kernel/development/' in obj for obj in objects)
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
      assert any('/kernel/development/' in obj for obj in objects)
      for name in ('development_prepare','development_step','xhci_route_fault_selftest',
                   'usb_midi_rx_owns_generation',
                   'midi_input_backpressure_selftest','usb_midi_in_stress_service',
                   'application_mapping_test','el0_context_create_watchdog_fixture'):
        assert name in symbols,name
      assert symbols['__el0_content_end']>symbols['__el0_text_start']
    application_symbols = {'console_command_dispatch', 'console_editor_feed'}
    assert not application_symbols.intersection(image_elf.symbols), build
    assert 'application_image' not in symbols and '__app_payload_start' not in symbols
    ro=image_elf.named['.rodata'];contents=image_elf.contents(ro)
    intervals=[]
    for name in members:
      first=image_elf.symbol('__application_'+name+'_start')
      last=image_elf.symbol('__application_'+name+'_end')
      lo,hi=first-ro[3],last-ro[3]
      assert first%4096==0 and 0<=lo<hi<=ro[5]
      assert contents[lo:hi]==(build/'applications'/name/'application.bin').read_bytes()
      intervals.append((lo,hi))
    for name in {'console','diagnostic'}-set(members):
      assert '__application_'+name+'_start' not in symbols
    intervals.sort();cursor=0;privileged=b''
    for lo,hi in intervals:
      assert lo>=cursor
      privileged+=contents[cursor:lo];cursor=hi
    privileged+=contents[cursor:]
    storage=symbols['__application_storage_end']-symbols['__application_storage_start']
    assert storage>=sum(hi-lo for lo,hi in intervals)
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
    if 'console' in members:
      application = Elf(build/'applications/console/application.elf',2)
      for name in ('console_command_dispatch','console_editor_feed'):
        assert name in application.symbols,name
      assert b'OrgOS> ' in (build/'applications/console/application.bin').read_bytes()
    print(environment,app,':',len(objects),'objects, image',
          (build/'kernel8.img').stat().st_size,'bytes, reserved end',
          hex(symbols['__image_phys_end']),'margin',
          hex(0x1000000-symbols['__image_phys_end']),
          '; EL0 payload/presentation, UART ownership PASS')
for catalogue,boot in [('console','console'),('diagnostic','none'),('both','console')]:
  for app in ('console','diagnostic'):
    a=Path('obj/production')/(catalogue+'-'+boot)/'applications'/app/'application.bin'
    b=Path('obj/development')/(catalogue+'-'+boot)/'applications'/app/'application.bin'
    if a.exists():assert a.read_bytes()==b.read_bytes()
print('Catalogue/image selection, isolation, privilege boundaries and bounds PASS')
print('No target execution, DMA integrity or MIDI performance result is inferred.')
