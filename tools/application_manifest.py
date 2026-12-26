"""Canonical literal build manifests, shared by configuration and validation."""
from pathlib import Path
import re

APPLICATIONS = {'console': 1, 'diagnostic': 2}
CATALOGUES = ('console', 'diagnostic', 'both')
RUNTIME = set(('start.S syscall.S syscall.c ipc.c console.c time.c usb.c '
               'memory.c system.c observation.c usb_observation.c '
               'midi_observation.c midi_ports.c midi_io.c').split())
SHARED = {'userspace/image_layout.S', 'common/memory.c', 'common/format.c'}


def assignments(path):
  result = {}
  for line in Path(path).read_text().replace('\\\n', ' ').splitlines():
    line = line.strip()
    if not line or line.startswith('#'):
      continue
    match = re.fullmatch(r'override ([A-Z_a-z0-9]+) :=\s*(.*)', line)
    if not match or match[1] in result or any(c in match[2] for c in '$`#;'):
      raise ValueError('invalid literal manifest assignment: '+str(path))
    result[match[1]] = match[2].split()
  return result


def catalogue(name):
  if name not in CATALOGUES:
    raise ValueError('unsupported catalogue')
  manifests = assignments('userspace/catalogues.mk')
  if set(manifests) != {'CATALOGUE_'+n for n in CATALOGUES}:
    raise ValueError('missing/unknown catalogue manifest')
  for members in manifests.values():
    if not members or len(members)>2 or len(set(members))!=len(members) or any(
        n not in APPLICATIONS for n in members):
      raise ValueError('invalid/duplicate application selector in catalogue')
  return manifests['CATALOGUE_'+name]


def application(name):
  if name not in APPLICATIONS:
    raise ValueError('unsupported application selector')
  spec = assignments('userspace/applications/'+name+'/application.mk')
  fields = ('NAME SOURCES ENTRY SHARED_SOURCES RUNTIME_SOURCES OPT '
            'SECTION_FLAGS LINK_FLAGS').split()
  if set(spec) != {'USER_'+n for n in fields} or spec['USER_NAME'] != [name]:
    raise ValueError('incomplete/invalid application manifest '+name)
  if spec['USER_ENTRY'] != ['_start'] or spec['USER_OPT'] not in (['-O2'], ['-Os']):
    raise ValueError('unapproved application entry/compiler policy')
  if spec['USER_SECTION_FLAGS'] not in ([], ['-ffunction-sections','-fdata-sections']) or spec['USER_LINK_FLAGS'] not in ([],['--gc-sections']):
    raise ValueError('unapproved application flags')
  sources = spec['USER_SOURCES']+spec['USER_SHARED_SOURCES']+spec['USER_RUNTIME_SOURCES']
  if not sources or len(set(sources)) != len(sources):
    raise ValueError('missing/duplicate source input')
  private = 'userspace/applications/'+name+'/'
  runtime = {'userspace/runtime/'+n for n in RUNTIME}
  for source in sources:
    if not re.fullmatch(r'[A-Za-z_0-9/]+\.(c|S)',source) or '..' in source or not Path(source).is_file():
      raise ValueError('invalid/missing application source '+source)
    if source not in SHARED|runtime and not source.startswith(private):
      raise ValueError('unapproved application source '+source)
  return spec


if __name__ == '__main__':
  import argparse
  parser=argparse.ArgumentParser(description=__doc__)
  parser.add_argument('--catalogue',required=True)
  args=parser.parse_args()
  try:
    for member in catalogue(args.catalogue):
      application(member)
    print('validated')
  except (ValueError,OSError) as error:
    parser.exit(1,str(error)+'\n')
