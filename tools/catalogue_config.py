#!/usr/bin/env python3
"""Validate trusted firmware selection and generate canonical configuration."""
import argparse
import json
from pathlib import Path
import sys
sys.dont_write_bytecode=True
from application_manifest import application, catalogue


def write(path, contents):
  path.parent.mkdir(parents=True,exist_ok=True)
  if not path.exists() or path.read_text()!=contents:
    temporary=path.with_suffix(path.suffix+'.tmp')
    temporary.write_text(contents);temporary.replace(path)


def main():
  parser=argparse.ArgumentParser()
  parser.add_argument('--catalogue',required=True)
  parser.add_argument('--boot',required=True,choices=('console','none'))
  parser.add_argument('--firmware',required=True,choices=('production','development'))
  parser.add_argument('--output',required=True)
  args=parser.parse_args()
  try:
    members=catalogue(args.catalogue)
    if args.boot=='console' and 'console' not in members:
      raise ValueError('console boot requires console membership')
    specs={name:application(name) for name in members}
    configuration={'catalogue':args.catalogue,'members':members,'boot':args.boot,
                   'firmware':args.firmware,'applications':specs}
    output=Path(args.output)
    write(output/'configuration.json',json.dumps(configuration,sort_keys=True,indent=2)+'\n')
    test='diagnostic' if 'diagnostic' in members else 'console'
    write(output/'application.build.h','// Trusted build policy; membership is not authority.\n#pragma once\n'+
          '#define APPLICATION_BOOT_CONSOLE '+str(int(args.boot=='console'))+'\n'+
          '#define DEVELOPMENT_TEST_SELECTOR APPLICATION_'+test.upper()+'\n'+
          '#define APPLICATION_BUILD_COUNT '+str(len(members))+'U\n'+
          '#define APPLICATION_BUILD_MASK '+str(sum(1<<{'console':1,'diagnostic':2}[n] for n in members))+'U\n')
    for name,spec in specs.items():
      write(output/'applications'/name/'application.build',json.dumps(spec,sort_keys=True)+'\n')
  except (ValueError,OSError) as error:
    parser.exit(1,str(error)+'\n')
if __name__=='__main__':main()
