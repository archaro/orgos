# Ordinary C application startup

An OrgOS application defines `int main(void)`. Its trusted build
configuration selects `_start` from `userspace/runtime/start.S` as the
independently linked entry. Startup calls main with BL, calls `orgos_exit`
with its returned int, then executes BRK if EXIT unexpectedly returns.
It never returns through the incoming LR, which admission sets to zero.
The entry leaves the kernel-established 16-byte stack alignment intact.

[Image-aware admission](application-admission.md) owns the executable and
immutable mappings, private writable and stack backing, data-template
restoration, page scrubbing, zero BSS and deterministic initial registers.
Startup adds no data copying, BSS clearing or initialization descriptor.

Returning from main and explicitly calling `orgos_exit(int)` use the same
[EXIT service](application-termination.md). Signed int statuses, including
negative values, are normal completion values rather than syscall errors.
The wrapper sign-extends W0 to the canonical 64-bit argument. An unexpected
return from EXIT traps in the wrapper; startup's BRK is a second defensive
instruction rather than a completion convention.

There are no argc/argv, environment, standard streams, TLS, constructors,
destructors, atexit registration, dynamic relocation, heap initialization
or POSIX process startup. The [runtime calls](application-runtime.md) and
[freestanding support](freestanding-support.md) are OrgOS interfaces; no
external CRT, libc or compiler support archive is linked.

## Embedded diagnostic application

`userspace/applications/diagnostic/main.c` is a small example of ordinary C
execution. It calls NOP, GET_CONTEXT_ID and the echo endpoint, checks the
reply, then returns zero. Nonzero statuses identify an unsuccessful call.
The fixed procedure and production startup sequences are in the
[build guide](testing.md).

## Build inputs and limits

`application.mk` explicitly lists the entry, application, layout and runtime
sources. Compilation uses `-nostdinc`, owned/staged headers, general-register
instructions, strict alignment and independent linking. Layout validation
and embedding use only the checked ELF and generic image descriptor.

The fixed image has 128 KiB executable capacity, 32 KiB constants capacity,
four private data/BSS pages (16 KiB) and one 4 KiB stack per context. A guard
page precedes each stack. There is no dynamic executable loader or
allocator in userspace. Applications remain responsible for trapping so USB,
MIDI and console foreground work can progress.
