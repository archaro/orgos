#!/usr/bin/env python3
"""RAM-map regression using the checked application fixture."""
import sys
sys.dont_write_bytecode = True
from application_runtime_test import main

if __name__ == "__main__":
    main(ram_only=True)
