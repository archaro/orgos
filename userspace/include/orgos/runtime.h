// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>
#include <syscall_abi.h>

typedef int64_t orgos_status_t;

// Normal application completion, including nonzero signed exit statuses.
// A returned EXIT syscall takes a defensive synchronous trap, never a loop.
_Noreturn void orgos_exit(int status);
