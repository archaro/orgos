#!/usr/bin/env python3
"""Bind a compiled application object to its exact source/header/command inputs."""
import argparse
import sys
sys.dont_write_bytecode=True
import hashlib
import json
from pathlib import Path


def digest(path):
  return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def dependencies(path):
  rule=Path(path).read_text().replace('\\\n',' ').split('\n',1)[0]
  if ':' not in rule:
    raise ValueError('malformed application dependencies')
  return rule.split(':',1)[1].split()


def receipt(obj, dependency, stamp):
  files=dependencies(dependency)
  if not files:
    raise ValueError('missing source dependencies')
  return {'object':digest(obj),'command':json.loads(Path(stamp).read_text()),
          'inputs':{name:digest(name) for name in files}}


def main():
  parser=argparse.ArgumentParser()
  parser.add_argument('--object',required=True)
  parser.add_argument('--dependency',required=True)
  parser.add_argument('--stamp',required=True)
  args=parser.parse_args()
  try:
    result=receipt(args.object,args.dependency,args.stamp)
    target=Path(args.object+'.receipt.json');temporary=target.with_suffix('.tmp')
    temporary.write_text(json.dumps(result,sort_keys=True)+'\n');temporary.replace(target)
  except (ValueError,OSError) as error:parser.exit(1,str(error)+'\n')
if __name__=='__main__':main()
