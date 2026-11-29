# Baseline build and validation

`Makefile` builds the kernel from `src/*.c` and `src/*.S`. The baseline
contains no host regression suite or image-audit tools. On-device
functional diagnostics and synthetic self-tests remain available through
the [console](console.md).

## Build

Run from the repository root with GNU Make and an AArch64 GNU toolchain:

```sh
make
```

The default cross-toolchain prefix is `aarch64-linux-gnu-`. Override it
when needed, for example:

```sh
make CROSS=aarch64-none-elf-
```

The compiler targets Cortex-A72, GNU17, freestanding C, a static large
code model and general registers only. The linker uses `link.ld` to
produce `obj/kernel8.elf`; GNU objcopy converts its load addresses into
`kernel8.img`. No native C compiler or Python runtime is needed to build.

For a clean baseline build and a checksum to identify the installed image:

```sh
make clean
make -j4
sha256sum kernel8.img
```

`make clean` removes generated objects and the image. `make -B kernel8.img`
forces recompilation without first removing the object directory.

Compiler warnings, C static assertions and linker assertions remain
active. These enforce implementation contracts such as the shared C/ASM
exception-frame layout, image bounds and vector alignment. Runtime
mapping, exception, ownership and hardware-state checks remain active.

## On-device validation

Install `kernel8.img` on the existing Pi boot medium, preserving its
firmware, DTB and configuration. Use the UART console at 115200 baud.

- [Kernel/Pi procedure](higher-half-testing.md): startup, higher-half
  execution, SVC/IRQ state, EL0 isolation and contexts, allocator/DMA
  diagnostics, USB hotplug and sustained foreground operation.
- [MIDI procedure](midi-testing.md): application receive verification,
  external input/output observation and target-only synthetic diagnostics.
- [Console reference](console.md): command syntax, ownership restrictions
  and the distinction between synthetic checks and physical transfers.

A successful build establishes compilation and linkage, not boot, IRQ
handling, cache coherence, DMA integrity or physical MIDI delivery.
Record observed results, the image checksum and any skipped or unobserved
cases separately. The [hardware record](higher-half-testing.md) describes
the scope and limits of the reported Pi acceptance run; it is not a new
execution of the current image.
