#!/usr/bin/env python3
"""Focused actual application input/dispatch checks; transport is modeled."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
cc=shlex.split(os.environ.get('CC','cc'))
flags=['-std=gnu17','-O2','-Wall','-Wextra','-Werror',
       '-idirafter','userspace/include','-idirafter','obj/production/console-console/applications/console/include',
       '-idirafter','src']
with tempfile.TemporaryDirectory(prefix='orgos-console-restart-') as directory:
  executable=str(Path(directory)/'input')
  subprocess.run(cc+flags+['-Wno-misleading-indentation',
      'tools/console_restart_test.c','userspace/applications/console/editor.c',
      '-o',executable],check=True)
  subprocess.run([executable],check=True)
  executable=str(Path(directory)/'commands')
  sources=['common/format.c','tools/console_support_test.c']
  sources += ['userspace/applications/console/'+name+'.c' for name in [
      'commands','memory_commands','system_commands','usb_midi_commands',
      'usb_request_commands','midi_commands','midi_common','midi_port_commands','midi_io_commands','midi_work']]
  sources += ['userspace/runtime/'+name+'.c' for name in [
      'memory','system','observation','usb_observation','midi_observation',
      'midi_ports','midi_io']]
  subprocess.run(cc+flags+sources+['-o',executable],check=True)
  subprocess.run([executable],check=True)
