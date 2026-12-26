#!/usr/bin/env python3
"""Exercise actual multi-image build/publication failures in an isolated copy."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
sys.dont_write_bytecode=True
from user_image import Elf


def digest(path):
  return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
  root=Path.cwd()
  with tempfile.TemporaryDirectory(prefix='orgos-catalogue-build-') as temporary:
    work=Path(temporary)
    for directory in ('src','common','userspace','tools'):
      shutil.copytree(root/directory,work/directory,
                      ignore=shutil.ignore_patterns('__pycache__'))
    for name in ('Makefile','link.ld'):
      shutil.copy2(root/name,work/name)
    # Reuse only content-verified caches, with the same relative build paths.
    # The fixture also runs standalone with an initially empty cache.
    for selection in ('production/console-console','production/both-console'):
      source=root/'obj'/selection
      if source.exists():shutil.copytree(source,work/'obj'/selection)
    count=0

    def make(*arguments,fail=False,reason=None):
      nonlocal count
      result=subprocess.run(['make','-j4',*arguments],cwd=work,
                            capture_output=True,text=True)
      if bool(result.returncode)!=fail or (reason and reason not in result.stdout+result.stderr):
        raise AssertionError(str(arguments)+'\n'+result.stdout[-1500:]+result.stderr[-3500:])
      count+=1
      return result

    target=work/'kernel8.img'
    make()
    initial=digest(target)
    for arguments in [('APP=console',),('CATALOG=unknown',),('BOOT=unknown',),
        ('FIRMWARE=unknown',),('CATALOG=diagnostic','BOOT=console'),
        ('CATALOG=$(shell touch INJECTION)',),('DIAG=$(shell touch INJECTION)',),
        ('BOOT=$(shell touch INJECTION)',),('FIRMWARE=$(shell touch INJECTION)',)]:
      make(*arguments,fail=True)
      assert digest(target)==initial and not (work/'INJECTION').exists(), (arguments, (work/'INJECTION').exists())
    both=('CATALOG=both','BOOT=console')
    make(*both)
    build=work/'obj/production/both-console'
    apps=build/'applications'
    make(*both,'userspace-check')
    published=digest(target)

    def corruption(path,contents,reason,selection=both,check_only=False):
      saved=path.read_bytes();stat=path.stat()
      path.write_bytes(contents)
      os.utime(path,ns=(stat.st_atime_ns,stat.st_mtime_ns))
      make(*selection,*(['userspace-check'] if check_only else []),fail=True,reason=reason)
      assert digest(target)==published
      path.write_bytes(saved)
      make(*selection)
      assert digest(target)==published

    corruption(apps/'diagnostic/application.bin',b'invalid','payload')
    path=apps/'diagnostic/application.json'
    malformed=json.loads(path.read_text());malformed['entry']+=4
    corruption(path,(json.dumps(malformed)+'\n').encode(),'metadata inconsistent')
    path=apps/'console/application.image.inc'
    corruption(path,path.read_bytes()+b'// stale\n','embedding')
    path=build/'application.catalogue.inc'
    corruption(path,path.read_bytes()+b'// stale\n','catalogue embedding')
    path=apps/'diagnostic/applications/diagnostic/main.o.receipt.json'
    corruption(path,b'{}\n','source/header/command identity')
    path=work/'userspace/applications/diagnostic/main.c'
    corruption(path,path.read_bytes()+b'\n// content changed without mtime\n',
               'source/header/command identity')
    path=apps/'diagnostic/commands/link'
    changed=json.loads(path.read_text());changed['command'].append('--gc-sections')
    corruption(path,(json.dumps(changed)+'\n').encode(),'metadata inconsistent',check_only=True)
    path=apps/'console/include/system_abi.h'
    corruption(path,path.read_bytes()+b'// stale ABI\n','source/header/command identity')

    path=build/'kernel/application.diagnostic.o'
    embedded=Elf(path,1);offset=embedded.named['.application.diagnostic'][4]
    changed=bytearray(path.read_bytes());changed[offset]^=1
    corruption(path,bytes(changed),'stale embedded object')
    path=build/'kernel8.elf'
    linked=Elf(path,2);ro=linked.named['.rodata']
    offset=ro[4]+linked.symbol('catalogue')-ro[3]+32+32
    changed=bytearray(path.read_bytes());changed[offset]^=4
    corruption(path,bytes(changed),'stale linked canonical descriptor')
    path=build/'kernel8.img'
    changed=bytearray(path.read_bytes());changed[-1]^=1
    corruption(path,bytes(changed),'stale raw kernel image')

    manifest=work/'userspace/catalogues.mk'
    original=manifest.read_text()
    for value in ('console unknown','console console','',
                  '$(shell touch INJECTION)'):
      manifest.write_text(original.replace('CATALOGUE_both := console diagnostic',
                                          'CATALOGUE_both := '+value))
      make(*both,fail=True)
      assert digest(target)==published and not (work/'INJECTION').exists()
    manifest.write_text(original)
    # The explicit source manifest, rather than output shape, defines authority.
    source_manifest=work/'userspace/applications/diagnostic/application.mk'
    saved=source_manifest.read_text()
    source_manifest.write_text(saved.replace('userspace/applications/diagnostic/main.c',
        'userspace/applications/diagnostic/main.c userspace/applications/console/main.c'))
    make(*both,fail=True,reason='unapproved application source')
    assert digest(target)==published
    source_manifest.write_text(saved)
    # A real compiler-generated dependency on another application's private
    # header is rejected even though the program compiles and links.
    private=work/'userspace/applications/console/catalogue_private_test.h'
    private.write_text('#pragma once\n')
    source=work/'userspace/applications/diagnostic/main.c'
    saved_source=source.read_text()
    source.write_text('#include "../console/catalogue_private_test.h"\n'+saved_source)
    make(*both,fail=True,reason='unapproved application dependency')
    assert digest(target)==published
    source.write_text(saved_source);private.unlink()
    make(*both)
    # One app's flags must rebuild its own object and leave its peer intact.
    console_object=apps/'console/applications/console/main.o'
    diagnostic_object=apps/'diagnostic/applications/diagnostic/main.o'
    console_stamp=console_object.stat().st_mtime_ns
    diagnostic_stamp=diagnostic_object.stat().st_mtime_ns
    source_manifest.write_text(saved.replace('USER_OPT := -O2','USER_OPT := -Os'))
    make(*both)
    assert diagnostic_object.stat().st_mtime_ns!=diagnostic_stamp
    assert console_object.stat().st_mtime_ns==console_stamp
    assert '-Os' in json.loads((apps/'diagnostic/commands/c').read_text())['command']
    assert '-Os' in json.loads((apps/'console/commands/c').read_text())['command']
    source_manifest.write_text(saved);make(*both)
    # Reorder without cleaning; placement follows the authoritative manifest.
    manifest.write_text(original.replace('CATALOGUE_both := console diagnostic',
                                        'CATALOGUE_both := diagnostic console'))
    make(*both)
    elf=Elf(build/'kernel8.elf',2)
    assert elf.symbol('__application_diagnostic_start')<elf.symbol('__application_console_start')
    manifest.write_text(original);make(*both)
    make('CATALOG=both','BOOT=none')
    cfg=json.loads((work/'obj/production/both-none/configuration.json').read_text())
    assert cfg['boot']=='none' and len(cfg['members'])==2
    make(*both)
    # Environment and procedure changes use independent objects and invalidate
    # kernel procedure consumers without rebuilding either ordinary image.
    development=(*both,'FIRMWARE=development')
    make(*development,'DIAG=foreground-profile')
    procedure=work/'obj/development/both-console/kernel/development/procedures.o'
    foreground=digest(procedure)
    user=work/'obj/development/both-console/applications/console/applications/console/main.o'
    user_stamp=user.stat().st_mtime_ns
    make(*development,'DIAG=console-fault')
    assert digest(procedure)!=foreground and user.stat().st_mtime_ns==user_stamp
    make(*development,'DIAG=foreground-profile')
    assert digest(procedure)==foreground and user.stat().st_mtime_ns==user_stamp
    assert json.loads((work/'obj/development/both-console/configuration.json').read_text())['firmware']=='development'
    make(*both)
    published=digest(target)
    script=work/'link.ld';saved_script=script.read_text()
    script.write_text(saved_script.replace('__kernel_end = .;',
                                          '__kernel_end = . + 0x1000000;'))
    make(*both,fail=True,reason='Physical image capacity')
    assert digest(target)==published
    script.write_text(saved_script);make(*both)
    # Return to a cached singleton and check its publication and missing member.
    make()
    elf=Elf(work/'obj/production/console-console/kernel8.elf',2)
    assert '__application_diagnostic_start' not in elf.symbols
    assert digest(target)==initial
    print('Catalogue build: '+str(count)+' actual builds/checks; raw selection, manifests,')
    print('source/header/command receipts, stale embeddings, per-app flags, order, boot,')
    print('environment/procedure changes, singleton return, overflow and atomic publication PASS')


if __name__=='__main__':main()
