#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Content-track an effective build command and its executable identity."""
import json
from pathlib import Path
import shutil
import subprocess
import sys


def main():
  destination = Path(sys.argv[1])
  command = sys.argv[2:]
  executable = shutil.which(command[0])
  if executable is None:
    raise SystemExit("Build tool unavailable: " + command[0])
  executable = Path(executable).resolve()
  identity = executable.stat()
  version = subprocess.check_output([str(executable), "--version"], text=True)
  contents = json.dumps({"command": command, "executable": str(executable),
      "mtime_ns": identity.st_mtime_ns, "size": identity.st_size,
      "version": version}, sort_keys=True, indent=2) + "\n"
  if destination.exists() and destination.read_text() == contents:
    return
  destination.parent.mkdir(parents=True, exist_ok=True)
  temporary = destination.with_suffix(".tmp")
  temporary.write_text(contents)
  temporary.replace(destination)


if __name__ == "__main__":
  main()
