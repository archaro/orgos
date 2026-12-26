#!/usr/bin/env python3
"""Production MMU initialization with modeled architecture/CPU aliases."""
import sys
sys.dont_write_bytecode = True
from application_runtime_test import main
main(boot_only=True)
