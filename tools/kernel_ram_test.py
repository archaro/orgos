#!/usr/bin/env python3
"""Final RAM-map regression using the existing checked application fixture."""
import sys
sys.dont_write_bytecode = True
from application_capacity_test import main

if __name__ == "__main__":
    main(ram_only=True)
