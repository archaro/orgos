# Historical higher-half controllers

These sources preserve the earlier pure-controller regressions while
removing their transitional runtime implementations from `src/`.
`make check` still runs the original native tests against these copies.
They establish historical simulated contracts, not the final hardware
architecture. No source in this directory is linked into `kernel8.img`.

The assembly, old EL0 fixture, console and image-audit scripts are
archival reference material. They require the corresponding historical
linked artifacts and do not validate the final kernel. Current ELF/raw
image audits are in `tools/check_kernel.py` and run from `make`.

See the current architecture in
[the kernel guide](../../docs/higher-half-kernel.md).
