#!/usr/bin/env python3
"""Publish a successfully built selection by bytes and atomic replacement."""
import argparse
from pathlib import Path
import tempfile


def publish(source, destination):
  contents = source.read_bytes()
  if destination.exists() and destination.read_bytes() == contents:
    return False
  temporary = None
  try:
    with tempfile.NamedTemporaryFile(dir=destination.parent,
                                    prefix=destination.name + ".",
                                    delete=False) as stream:
      temporary = Path(stream.name)
      stream.write(contents)
    temporary.chmod(0o644)
    temporary.replace(destination)
  finally:
    if temporary is not None:
      temporary.unlink(missing_ok=True)
  return True


def main():
  parser = argparse.ArgumentParser(description=__doc__)
  parser.add_argument("source", type=Path)
  parser.add_argument("destination", type=Path)
  args = parser.parse_args()
  try:
    changed = publish(args.source, args.destination)
  except OSError as error:
    parser.exit(1, "Selected firmware publication failed: " + str(error) +
                "; no replacement published.\n")
  print("Selected firmware: " + str(args.source) +
        (" published to " if changed else " already matches ") +
        str(args.destination))


if __name__ == "__main__":
  main()
