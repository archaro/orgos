#!/usr/bin/env python3
"""Native production mapping tests; simulated RAM, no AArch64 execution."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix="orgos-map-") as temp:
  for code in ("0xe2000", "0x220000"):
    executable = str(Path(temp) / ("map-" + code))
    subprocess.run([os.environ.get("HOST_CC", "cc"), "-std=gnu17", "-O2",
                    "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined",
                    "-fno-sanitize-recover=all", "-fno-pie", "-no-pie",
                    "-ffunction-sections", "-fdata-sections", "-Isrc",
                    "-DTEST_DIAGNOSTIC_PA=" + code,
                    "tests/kernel_map_host.c", "src/kernel_map.c",
                    "src/kernel_user_code.c", "src/mmu_tables.c", "src/page.c",
                    "-Wl,--gc-sections", "-o", executable], cwd=ROOT, check=True)
    subprocess.run([executable], check=True)
