#!/usr/bin/env python3
"""External binary UART acceptance. Install pyserial separately; close PuTTY.

The captured bytes establish external UART reception, not just FIFO
acceptance. This utility does not generate or capture MIDI traffic.
"""
import argparse
import math
from pathlib import Path
import sys
import time

READY = b"EL0 terminal acceptance: READY\r\n"
PAYLOAD = bytes.fromhex("41 00 0d 0a 7f 80 ff 1b")
FRAME = b"<BIN>" + PAYLOAD + b"</BIN>\r\n"
# Deliberate departing-owner partial command, without a delimiter.
RESIDUAL = b"uptime"
NOTICE = b"Press Enter to resume diagnostics.\r\n"
PROMPT = b"OrgOS> "


class Exchange:
  def __init__(self, port, timeout, clock=time.monotonic):
    self.port = port
    self.clock = clock
    self.deadline = clock() + timeout
    self.capture = bytearray()
    self.cursor = 0

  def pump(self):
    if self.clock() >= self.deadline:
      raise TimeoutError("serial deadline expired: missing/truncated response")
    self.capture.extend(self.port.read(4096))

  def until(self, token):
    while True:
      index = self.capture.find(token, self.cursor)
      if index >= 0:
        end = index + len(token)
        result = bytes(self.capture[self.cursor:end])
        self.cursor = end
        return result
      self.pump()

  def send(self, data):
    if self.clock() >= self.deadline:
      raise TimeoutError("serial deadline expired before write")
    if self.port.write(data) != len(data):
      raise RuntimeError("short host serial write")

  def until_or_failure(self, expected):
    failures = (b"Terminal acceptance refused:", b"Terminal acceptance: FAIL",
                b"Terminal acceptance: UNAVAILABLE")
    while expected not in self.capture[self.cursor:]:
      for token in failures:
        if token in self.capture[self.cursor:]:
          self.until(token)
          reason = self.until(b"\n")
          raise ValueError("Pi setup: " + token.decode("ascii") +
                           reason.decode("ascii", "replace").rstrip())
      self.pump()
    return self.until(expected)

  def ready(self):
    self.until_or_failure(READY)

  def exact(self, expected):
    try:
      while len(self.capture) - self.cursor < len(expected):
        self.pump()
    except TimeoutError as error:
      actual = bytes(self.capture[self.cursor:])
      raise TimeoutError(f"deadline: missing binary bytes, got {len(actual)}/"
                         f"{len(expected)}: {actual.hex(' ')}") from error
    actual = bytes(self.capture[self.cursor:self.cursor + len(expected)])
    self.cursor += len(expected)
    if actual != expected:
      raise ValueError(f"binary frame mismatch: expected {expected.hex(' ')}, "
                       f"received {actual.hex(' ')}")

  def quiet(self, seconds):
    end = self.clock() + seconds
    while self.clock() < end:
      if len(self.capture) != self.cursor:
        raise ValueError("unexpected bytes during the measured quiet interval")
      self.pump()
    if len(self.capture) != self.cursor:
      raise ValueError("unexpected bytes during the measured quiet interval")

  def result_boundary(self):
    prefixes = (b"\r\nTerminal returned to EL1.\r\n", b"Terminal acceptance: ")
    while True:
      available = bytes(self.capture[self.cursor:])
      if any(available.startswith(p) for p in prefixes):
        return
      if available and not any(p.startswith(available) for p in prefixes):
        raise ValueError("unexpected bytes after binary frame: " +
                         available.hex())
      self.pump()


def verify(exchange, case, context=0, hold_seconds=0, notify=print):
  command = f"terminal acceptance {case} {context}\r".encode("ascii")
  exchange.send(command + (RESIDUAL if case == "reset" else b""))
  if case != "reset":
    exchange.ready()
    exchange.send(PAYLOAD + (b"" if case in ("midi", "duplex") else RESIDUAL))
    exchange.exact(FRAME) # No searching past leaked peer/diagnostic bytes.
    notify("Binary frame verified: 41 00 0d 0a 7f 80 ff 1b", flush=True)
    if case in ("midi", "duplex"):
      notify("Workload remains active. Send the paced MIDI input now.",
             flush=True)
      exchange.quiet(hold_seconds)
      exchange.send(b"done" + RESIDUAL)
    exchange.result_boundary()
  exchange.until_or_failure(b"Terminal acceptance: ")
  result = exchange.until(b"\n")
  if not result.startswith(b"PASS "):
    raise ValueError("Pi diagnostic failed: " +
                     result.decode("ascii", "replace"))
  # Lifecycle reclamation may have emitted the notice before the result.
  while NOTICE not in exchange.capture:
    exchange.pump()
  exchange.cursor = len(exchange.capture)
  guard_start = exchange.cursor
  exchange.send(b"uptime\r\n") # Harmless text MUST be swallowed by guard.
  recovery = exchange.until(PROMPT)
  # Collect a possible extra CRLF prompt without treating it as normal input.
  end = exchange.clock() + 0.25
  while exchange.clock() < end:
    exchange.pump()
  recovery = bytes(exchange.capture[guard_start:])
  if b"uptime" in recovery or recovery.count(PROMPT) != 1:
    raise ValueError("recovery guard dispatched text or emitted extra prompts")
  exchange.cursor = len(exchange.capture)
  exchange.send(b"uptime\r")
  ordinary = exchange.until(PROMPT)
  if b"OrgOS uptime:" not in ordinary:
    raise ValueError("ordinary EL1 command input did not recover")
  notify("Pi acceptance PASS; delimiter and ordinary EL1 recovery verified.")


def main():
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument("-p", "--port", required=True,
                      help="COM3, /dev/ttyUSB0, etc.")
  parser.add_argument("--case", choices=("exit", "fault", "reset", "midi",
                                       "duplex"), default="exit")
  parser.add_argument("-i", "--context", type=int, choices=(0, 1), default=0)
  parser.add_argument("-o", "--capture", type=Path, required=True,
                      help="new raw capture file; existing files are refused")
  parser.add_argument("--timeout", type=float, default=90)
  parser.add_argument("--hold-seconds", type=float, default=15,
                      help="quiet MIDI overlap window before sending done")
  args = parser.parse_args()
  if (not math.isfinite(args.timeout) or
      not math.isfinite(args.hold_seconds) or
      args.timeout <= 0 or args.hold_seconds < 0):
    parser.error("timeouts must be positive; hold must be nonnegative")
  try:
    import serial # Optional external host dependency, never embedded/vendored.
  except ImportError:
    parser.error("install pyserial with: python -m pip install pyserial")
  exchange = None
  try:
    with args.capture.open("xb") as capture:
      try:
        with serial.Serial(args.port, 115200, bytesize=serial.EIGHTBITS,
                           parity=serial.PARITY_NONE,
                           stopbits=serial.STOPBITS_ONE,
                           timeout=0.1, write_timeout=2, xonxoff=False,
                           rtscts=False, dsrdtr=False) as port:
          exchange = Exchange(port, args.timeout)
          verify(exchange, args.case, args.context, args.hold_seconds)
      finally:
        if exchange is not None:
          capture.write(exchange.capture)
  except (OSError, ValueError, RuntimeError, TimeoutError,
          serial.SerialException) as error:
    print(f"FAIL: {error}; capture: {args.capture}", file=sys.stderr)
    return 1
  print(f"Raw capture saved: {args.capture}")
  return 0


if __name__ == "__main__":
  raise SystemExit(main())
