#!/usr/bin/env python3
"""Fixed boot configuration and real coordinator checks; hardware is modeled."""
import os
import sys
sys.dont_write_bytecode = True
from pathlib import Path
import shlex
import subprocess
import tempfile
from development_config import configuration, NAMES, PHYSICAL
import re
make_text=Path('Makefile').read_text().replace('\\\n',' ')
listed=re.search(r'SUPPORTED_DIAGNOSTICS := (.*)',make_text).group(1).split()
assert set(listed)==set(NAMES)

for name in NAMES:
  configuration(name,'console',0,3 if name in PHYSICAL else 0,0,
                0x1000000 if name.startswith('exact-dma-') else 0,30000)
invalid=[('unknown','console',0,0,0,0,30000),
         ('page','console',0,3,0,0,30000),
         ('raw-in','console',0,0,0,0,30000),
         ('page','console',1,0,0,0,30000),
         ('raw-in','console',0,3,1,0,30000),
         ('exact-dma-in','console',0,3,0,4097,30000),
         ('foreground-profile','diagnostic',0,0,0,0,30000),
         ('page','console',0,0,0,0,60001)]
for args in invalid:
  try: configuration(*args)
  except ValueError: pass
  else: raise AssertionError(args)
# Recovery is a closed trusted build selection, never a failure fallback.
for firmware, diag, recovery, valid in [
    ('production','none','on',False),
    ('development','ipc','on',False),
    ('development','foreground-profile','on',False),
    ('development','none','on',True),
    ('production','none','off',True),
    ('development','none','invalid',False)]:
  selected=subprocess.run(['make','-n','profile','APP=console',
      'FIRMWARE='+firmware,'DIAG='+diag,'RECOVERY='+recovery],
      stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
  assert (selected.returncode==0)==valid,(firmware,diag,recovery)
for name in ('console-fault','console-watchdog','console-completion'):
  try: configuration(name,'diagnostic',0,0,0,0,30000)
  except ValueError: pass
  else: raise AssertionError(name)
with tempfile.TemporaryDirectory(prefix='orgos-development-') as directory:
  work=Path(directory)
  for name in ['none','raw-in','raw-out','exact-dma-in','exact-dma-out']:
    (work/'development_selection.h').write_text(configuration(name,'console',0,
        0 if name=='none' else 3,0,0x1000000 if name.startswith('exact-dma-') else 0,30000))
    executable=work/'coordinator'
    subprocess.run(shlex.split(os.environ.get('CC','cc'))+[
        '-std=gnu17','-O2','-Wall','-Wextra','-Werror','-DORGOS_DEVELOPMENT=1',
        '-ffunction-sections','-fdata-sections','-Wl,--gc-sections',
        '-I'+str(work),'-idirafter','src','tools/development_test.c',
        '-o',str(executable)],check=True)
    subprocess.run([str(executable)],check=True)
with tempfile.TemporaryDirectory(prefix='orgos-development-context-') as directory:
  executable=str(Path(directory)/'contexts')
  subprocess.run(shlex.split(os.environ.get('CC','cc'))+[
      '-std=gnu17','-O2','-Wall','-Wextra','-Werror','-DORGOS_DEVELOPMENT=1',
      '-idirafter','src','tools/development_context_test.c',
      'src/development/contexts.c','-o',executable],check=True)
  subprocess.run([executable],check=True)
with tempfile.TemporaryDirectory(prefix='orgos-recovery-') as directory:
  executable=str(Path(directory)/'recovery')
  subprocess.run(shlex.split(os.environ.get('CC','cc'))+[
      '-std=gnu17','-O2','-Wall','-Wextra','-Werror','-DORGOS_DEVELOPMENT=0',
      '-idirafter','src','tools/development_recovery_test.c',
      'src/console_el0_context.c','-o',executable],check=True)
  subprocess.run([executable],check=True)
print('All named configurations and invalid parameter/environment cases PASS')
print('USB/DMA edges modeled; target transfers, cache and retirement remain unverified.')
