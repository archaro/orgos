// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct { int64_t status; uint64_t result; } orgos_syscall_result_t;

_Static_assert(sizeof(int) == 4 && sizeof(long) == 8 && sizeof(void *) == 8,
               "OrgOS runtime requires the LP64 int/pointer model");
_Static_assert(sizeof(int64_t) == 8 && sizeof(uint64_t) == 8 &&
               sizeof(size_t) == 8 && sizeof(uintptr_t) == 8,
               "OrgOS runtime register widths");
_Static_assert(sizeof(orgos_syscall_result_t) == 16 &&
               _Alignof(orgos_syscall_result_t) == 8 &&
               offsetof(orgos_syscall_result_t, status) == 0 &&
               offsetof(orgos_syscall_result_t, result) == 8,
               "AAPCS64 two-word integer aggregate return");

// Ordinary external call: memory may change, including published IPC replies.
// No pure/const attributes; architecture details stay out of public headers.
orgos_syscall_result_t orgos_syscall_raw(uint64_t operation,
    uint64_t arg0, uint64_t arg1, uint64_t arg2,
    uint64_t arg3, uint64_t arg4, uint64_t arg5);
