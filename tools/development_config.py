#!/usr/bin/env python3
"""Validate one fixed trusted boot procedure; emit no executable metadata."""
import argparse
import sys
sys.dont_write_bytecode=True
from pathlib import Path
import re
from application_manifest import catalogue

NAMES = ('none page page-run el1-svc el0-serial contexts context-fault '
         'context-cross context-alias mapping user-copy syscall ipc ipc-integration '
         'space-factory processes staged multiprocess watchdog pcie-dma msi-software msi-physical dma-owner dma-cache dma-edge '
         'dma-completion ep0-match ep0-late ep0-recovery out-stop cancellation '
         'route-fault disable-fault noops midi-out midi-wrap raw-out raw-in '
         'midi-in-stress midi-backpressure exact-dma-in exact-dma-out '
         'foreground-profile console-peers console-fault console-watchdog console-completion').split()
PHYSICAL = {'midi-out', 'midi-wrap', 'raw-out', 'raw-in', 'midi-in-stress',
            'exact-dma-in', 'exact-dma-out'}

def process_capacity():
  match=re.search(r'^#define PROCESS_CAPACITY ([0-9]+)$',
      Path('src/process_limits.h').read_text(),re.MULTILINE)
  if not match or int(match[1])<1:
    raise ValueError('process capacity must be a positive literal configuration')
  return int(match[1])


def configuration(name, catalogue_name, boot, context, port, cable, physical, duration):
  members=catalogue(catalogue_name)
  if name not in NAMES or boot not in ('console','none'):
    raise ValueError('unknown procedure or application')
  capacity=process_capacity()
  if not 0<=context<capacity or (context and name != 'watchdog'):
    raise ValueError('context applies only to watchdog and must be within capacity')
  if name in {'processes','staged'} and 'diagnostic' not in members:
    raise ValueError('process procedure requires the finite diagnostic application')
  if name in PHYSICAL:
    if not 1 <= port <= 4: raise ValueError('physical procedure requires port 1..4')
  elif port: raise ValueError('port applies only to physical procedures')
  if not 0 <= cable <= 15 or (cable and name not in ('midi-out','midi-wrap','raw-out')):
    raise ValueError('cable is invalid for this procedure')
  if name.startswith('exact-dma-'):
    if not physical or physical % 4096 or physical > 0xbffff000:
      raise ValueError('exact DMA requires a page-aligned PA below the DMA ceiling')
  elif physical: raise ValueError('PA applies only to exact DMA')
  if not 1 <= duration <= 60000:
    raise ValueError('duration must be 1..60000 ms')
  if duration != 30000 and name not in {'raw-in','raw-out','midi-in-stress',
      'exact-dma-in','exact-dma-out','foreground-profile'}:
    raise ValueError('duration is not configurable for this fixed procedure')
  console_procedures={'foreground-profile','console-fault','console-watchdog',
                      'console-completion','console-peers'}
  if name in console_procedures and (boot!='console' or 'console' not in members):
    raise ValueError('selected console procedure requires console boot policy')
  if name not in console_procedures|{'none'} and boot!='none':
    raise ValueError('fixed procedure requires BOOT=none')
  if name=='console-peers' and set(members)!={'console','diagnostic'}:
    raise ValueError('console-peers requires both ordinary application images')
  if name=='multiprocess' and set(members)!={'console','diagnostic'}:
    raise ValueError('multiprocess requires both ordinary application images')
  return '\n'.join([
      '// Generated fixed trusted development selection.', '#pragma once',
      'typedef enum { ' + ', '.join('DEV_'+n.upper().replace('-','_') for n in NAMES) + ' } development_procedure_t;',
      '#define DEVELOPMENT_PROCEDURE DEV_'+name.upper().replace('-','_'),
      '#define DEVELOPMENT_NAME "'+name+'"',
      '#define DEVELOPMENT_PHYSICAL '+str(int(name in PHYSICAL)),
      '#define DEVELOPMENT_CONTEXT '+str(context)+'U',
      '#define DEVELOPMENT_PORT '+str(port)+'U',
      '#define DEVELOPMENT_CABLE '+str(cable)+'U',
      '#define DEVELOPMENT_PA '+str(physical)+'ULL',
      '#define DEVELOPMENT_DURATION_US '+str(duration*1000)+'ULL', ''])

def main():
  p=argparse.ArgumentParser(description=__doc__)
  p.add_argument('--output', required=True)
  p.add_argument('--procedure', default='none')
  p.add_argument('--catalogue', required=True)
  p.add_argument('--boot',required=True)
  for field in ('context','port','cable','pa','duration'):
    p.add_argument('--'+field, default='30000' if field=='duration' else '0')
  a=p.parse_args()
  try:
    values=[]
    for field in ('context','port','cable','pa','duration'):
      value=getattr(a,field)
      if not value or any(c not in '0123456789' for c in value):
        raise ValueError(field+' must be an unsigned decimal integer')
      values.append(int(value))
    data=configuration(a.procedure,a.catalogue,a.boot,*values)
  except ValueError as error: p.error(str(error))
  target=Path(a.output)
  if not target.exists() or target.read_text()!=data:
    target.parent.mkdir(parents=True,exist_ok=True)
    target.write_text(data)
if __name__=='__main__':main()
