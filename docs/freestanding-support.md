# Freestanding application headers and shared support

OrgOS supplies a small GNU17 C interface under `userspace/include/` and
four byte-oriented memory routines in `common/memory.c`, and the OrgOS
formatter compiled independently from `common/format.c`. This is not a
complete C library. [Syscall/IPC and termination wrappers](
application-runtime.md) and [ordinary C startup](application-startup.md)
are available. Allocation, streams, locale and multibyte
facilities remain unimplemented.

## Ownership and requirements

The six fundamental headers are independently implemented OrgOS source
under the project's MIT licence (`LICENSES/MIT.txt`). No GCC, glibc, Linux,
LLVM, musl or other library header implementation is copied, adapted or staged.
The common memory bodies are independently implemented MIT-licensed OrgOS
source compiled separately for the kernel and application.

The supported contract is GCC GNU17 on little-endian AArch64 LP64, compiled
for Cortex-A72 with general registers only and strict alignment. These headers target that compiler/ABI contract.

The definitions use GCC's documented [predefined type and limit
macros and integer constant constructors][gcc-types],
[offset builtin][gcc-offset] and [greatest target type alignment][gcc-align].
Constant construction follows the compiler-selected integer types.
Alignment is a type-layout property even when executable FP/SIMD
operations are excluded. [AAPCS64][aapcs] defines the target data-model and
fundamental alignment requirements. [C language requirements][c-language]
for these interfaces are the basis for the GNU17 definitions; no standard
library implementation is used as a source template.

[gcc-types]: https://gcc.gnu.org/onlinedocs/cpp/Common-Predefined-Macros.html
[gcc-offset]: https://gcc.gnu.org/onlinedocs/gcc/Offsetof.html
[gcc-align]: https://gcc.gnu.org/onlinedocs/gcc/Common-Attributes.html
[aapcs]: https://github.com/ARM-software/abi-aa/blob/main/aapcs64/aapcs64.rst
[c-language]: https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf

## Header interfaces

| Header | Supported definitions |
| --- | --- |
| `stddef.h` | `size_t`, `ptrdiff_t`, `wchar_t`, `max_align_t` |
| | `NULL`, `offsetof` |
| `stdint.h` | Exact/least/fast 8/16/32/64-bit families and their limits |
| | Pointer/maximum-width types, limits and constant macros |
| | Size, pointer-difference, wchar, wint and signal-atomic limits |
| `stdbool.h` | `_Bool` alias, true/false and the standard defined marker |
| `limits.h` | Byte, char, short, int, long and long-long limits |
| `string.h` | `memset`, `memcpy`, `memmove`, `memcmp` only |
| `stdarg.h` | `va_list`, `va_start`, `va_end`, `va_arg`, `va_copy` |

`stdarg.h` defines the GNU17 interface directly in terms of GCC's
`__builtin_va_list` and variadic builtins. It includes no compiler/library
header source or compatibility extensions for hosted libraries. Use valid
promoted types and normal va_start/va_end/va_copy lifetime rules. The target
build checks it with the existing general-register-only compiler contract.

`size_t` and `ptrdiff_t` use the compiler's underlying types: unsigned long
and signed long, each eight bytes. `wchar_t` is four-byte unsigned int.
Plain char is unsigned in the default target configuration; `limits.h`
also follows the compiler's signed-char selection when explicitly changed.
The target uses 8-bit bytes, 16-bit short, 32-bit int, 64-bit long and
long long, and 64-bit pointers.

`max_align_t` is an independently chosen aggregate with a byte array aligned
to `__BIGGEST_ALIGNMENT__`. Its size and alignment are both 16 bytes on this
target. No particular library's representation is reproduced. The type contains no FP value and requires no executable FP instructions. `offsetof` uses the builtin for
padded, nested and array-member designators. `NULL` is a C void-pointer
null constant. There is no C++ or C23 compatibility layer.

Integer typedefs follow the corresponding predefined types independently:
fast 16/32-bit types are 64-bit long, unlike their exact-width counterparts.
Limits retain the promoted underlying expression types. Signed minima use
negative maximum minus one, without signed overflow. Unsigned maxima retain
the required promoted types, including int for the narrow unsigned types.
Documented compiler constant constructors produce unsuffixed small
constants, U for 32-bit unsigned, and L/UL for 64-bit/maximum-width types.
In particular, long and long long
are not treated as interchangeable. GNU `__int128` is not an exported
integer family here; `intmax_t` follows the compiler's 64-bit definition.

The wchar, wint and signal-atomic limits do not introduce `wint_t`,
`sig_atomic_t`, wide-character functions or signal handling. Those typedefs
belong to interfaces not supplied here. `MB_LEN_MAX` is deliberately absent
because OrgOS establishes no locale or multibyte encoding contract.
`string.h` advertises no unimplemented string functions. These
subsets do not establish full standard-header or ISO C library conformance.

## Memory contracts and compilation

`memset` converts the int value to unsigned char and fills exactly count
bytes. `memcpy` copies nonoverlapping bytes; its restrict contract does not
permit overlap. Both return the original destination. `memmove` supports
overlap and identity, selecting direction by uintptr_t address order. That
preserves the existing target assumption of flat, numerically ordered data
addresses and round-trippable pointer-sized integers.

`memcmp` reads unsigned bytes, returns zero for equality, and otherwise
subtracts the first differing byte pair as int. Only the sign of a nonzero
result is a general C-library guarantee. All four routines preserve bytes
outside their requested extents. Zero-length calls require valid arguments,
including valid one-past markers; no general null/invalid-pointer extension
is promised.

The kernel retains `src/string.h` and its existing compiler-header include
environment. Its common object uses the kernel large code model. Applications
use the OrgOS-owned headers and the small code model. The two independent
objects are:

```text
obj/FIRMWARE/CATALOG-BOOT/kernel/common/memory.o
obj/FIRMWARE/CATALOG-BOOT/applications/NAME/common/memory.o
```

The diagnostic application configuration explicitly includes
`common/memory.c` in its support source list. There is no shared linked
kernel object, library search path, runtime archive or automatic libgcc
linkage.

Both memory compilations alone add
`-fno-tree-loop-distribute-patterns`. GCC documents that the [loop-pattern
pass][gcc-patterns] can generate library calls. The scoped guard prevents loop-to-library substitution rather than
relying on `-fno-builtin` as a complete prohibition of generated calls.
Other objects retain their optimization settings. Both common objects keep
existing freestanding, general-register-only and strict-alignment flags.

[gcc-patterns]: https://gcc.gnu.org/onlinedocs/gcc/Optimize-Options.html

## Shared formatter

Applications include `orgos/format.h`; the kernel keeps `src/format.h`.
Both reference the same `common/format.h` contract. `common/format.c` is
independently compiled into kernel and application objects, using each
environment's headers and compiler flags. No kernel object, symbol address
or private header is linked into userspace. The formatter remains OrgOS MIT
source and depends only on freestanding stdarg, bool, size and integer types.

`format_vprintf_checked(output, context, fmt, args)` accepts a boolean
character callback. It returns false on the first rejected character and
never calls the sink again, including during padding, strings or numeric
output. NULL sink/format returns false without output. Accepted output is
not rolled back; failure does not establish a safe retry position. The
caller owns va_list lifetime and any required va_copy before reuse.

The existing `format_vprintf()` void-callback interface adapts a trusted
infallible sink to the same implementation. It retains NULL no-op behavior.
EL0 presentation uses the checked interface, propagates failure through
COMMAND_OUTPUT_ERROR, and retains its own 128-byte staging/flush boundary.
The formatter performs no UART, IPC, allocation or implicit newline work.

Supported conversions are `%s`, `%c`, `%p`, `%d`, `%i`, `%u`, `%x`, `%X`
and `%%`. Integer lengths are default int, `l`, `ll` and `z` (`ptrdiff_t`
for signed, `size_t` for unsigned). Numeric widths accept decimal digits
and optional zero padding, saturating at 256. `%p` emits a fixed-width
lowercase pointer with `0x`; strings and characters ignore field width.
Unsupported conversions emit `%?`; a bare final `%` emits `%`, while an
incomplete length modifier emits nothing. There is no precision, floating
point, dynamic width, `%n` or full printf compatibility. Callers must use
valid matching types; compiler format attributes check console wrappers.

Strings must be valid NUL-terminated caller storage; NULL `%s` emits
`(null)`. Width saturation bounds numeric padding, not total output or
string traversal. A sink can impose an output limit and report failure.
No callback pointer or supplied storage is retained after return.

## Application-private argument helpers

The console's `args.h` owns reusable local token parsing without kernel
dependencies. It accepts valid NUL-terminated input and non-NULL cursor/
destination pointers. It recognizes all six ASCII whitespace characters,
case-sensitive complete words and complete argument-free subcommands.
Successful token matches advance past whitespace; failures leave both the
cursor and destination unchanged. Complete commands validate the suffix
before committing. Callers must validate the entire argument list before
issuing any service request with effects.

Unsigned decimal supports uint32 and full uint64; hexadecimal supports
uint64 with optional `0x`/`0X`. Signs, missing digits, overflow and trailing
token junk reject. MIDI byte syntax is exactly two hex digits without a
prefix. Numeric zero remains valid; each command checks its own semantic
ranges. These helpers introduce no quoting, expansion or shell language.

## Include and dependency boundary

Userspace retains `-nostdinc`. Explicit include paths admit only
`userspace/include/` and the selected build's staged ABI directory.
Only `syscall_abi.h`, `ipc_abi.h`, `console_abi.h`, `time_abi.h` and
`usb_abi.h` are staged from the kernel. Common memory compilation needs only
the OrgOS public include path. It never gains `-Isrc`, compiler include
directories, host headers or
sysroot headers.

Userspace uses `-MD -MP` so dependency observations include system-marked
headers as well. The validator checks every observed dependency: the
selected application's own sources/private headers, the owned freestanding
and OrgOS public headers, five staged ABI headers, and approved shared image
and memory/formatter sources, the exact common formatter header, owned
stdarg and public formatting interface. Kernel-private and other external
dependencies reject.
Input objects must belong to the selected userspace output tree. Existing
ELF, section, relocation, namespace and artifact-publication checks remain.
Missing public headers cannot silently fall back to system headers.
