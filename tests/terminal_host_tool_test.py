#!/usr/bin/env python3
"""Serial protocol tests; no serial device, pyserial or physical evidence."""
import importlib.util
import sys
from pathlib import Path

sys.dont_write_bytecode = True

path = Path(__file__).resolve().parents[1] / "tools/terminal_acceptance.py"
spec = importlib.util.spec_from_file_location("terminal_acceptance", path)
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)


class Serial:
  def __init__(self, bad=b"", truncate=False, guard_bad=False, double=False,
               refused=b""):
    self.pending = bytearray()
    self.now = 0
    self.bad = bad
    self.truncate = truncate
    self.guard_bad = guard_bad
    self.double = double
    self.guard = False
    self.hold = False
    self.refused = refused

  def read(self, count):
    self.now += 0.02
    result = bytes(self.pending[:min(count, 3)])
    del self.pending[:len(result)]
    return result

  def write(self, data):
    if data.startswith(b"terminal acceptance"):
      if self.refused:
        self.pending.extend(self.refused)
        return len(data)
      self.hold = b" midi " in data or b" duplex " in data
      if b" reset " in data:
        self.pending.extend(b"Terminal acceptance setup: reset\r\n" +
                            tool.NOTICE +
                            b"Terminal acceptance: PASS (reset)\r\n")
        self.guard = True
      else:
        self.pending.extend(b"trusted preamble\r\n" + tool.READY)
    elif data.startswith(tool.PAYLOAD):
      assert data == tool.PAYLOAD + (b"" if self.hold else tool.RESIDUAL)
      self.pending.extend(self.bad + tool.FRAME[:-1] if self.truncate else
                          self.bad + tool.FRAME)
      if not self.truncate and not self.hold:
        # Notice before result: legal immediate lifecycle reconciliation.
        self.pending.extend(b"\r\nTerminal returned to EL1.\r\n" +
                            tool.NOTICE +
                            b"Terminal acceptance: PASS (case)\r\n")
        self.guard = True
    elif data == b"done" + tool.RESIDUAL and self.hold:
      self.pending.extend(b"Terminal acceptance: PASS (case)\r\n" +
                          tool.NOTICE)
      self.guard = True
    elif data == b"uptime\r\n" and self.guard:
      self.pending.extend(b"OrgOS uptime: BAD\r\n" if self.guard_bad else b"")
      self.pending.extend(tool.PROMPT)
      if self.double:
        self.pending.extend(tool.PROMPT)
      self.guard = False
    elif data == b"uptime\r":
      self.pending.extend(b"OrgOS uptime: 1s\r\n" + tool.PROMPT)
    else:
      raise AssertionError(data)
    return len(data)


def run(serial, error=None, case="exit"):
  exchange = tool.Exchange(serial, 20, clock=lambda: serial.now)
  try:
    tool.verify(exchange, case, hold_seconds=0.25, notify=lambda *a, **k: None)
    assert error is None
    assert case == "reset" or tool.PAYLOAD in exchange.capture
  except (ValueError, TimeoutError) as failure:
    assert error and error in str(failure), str(failure)


run(Serial())
run(Serial(bad=b"PEER-MUST-NOT-APPEAR"), "binary frame mismatch")
run(Serial(truncate=True), "deadline")
run(Serial(guard_bad=True), "recovery guard")
run(Serial(double=True), "recovery guard")
run(Serial(), case="midi")
run(Serial(), case="reset")
for reason in (b"arm automatic RX verification for 600 first",
               b"busy.", b"MIDI generator start: NOT_OPEN"):
  for case in ("midi", "reset"):
    port = Serial(refused=b"Terminal acceptance refused: " + reason + b"\r\n")
    run(port, error=reason.decode("ascii"), case=case)
    assert port.now < 1 # Full refusal line, not the serial deadline.
print("Host serial framing/truncation/extra bytes/recovery tests: PASS")
