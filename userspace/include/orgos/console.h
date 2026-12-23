#pragma once

#include <stddef.h>
#include <console_abi.h>
#include <orgos/runtime.h>

typedef struct {
  orgos_status_t status;
  size_t count; // Returned READ bytes or accepted WRITE bytes; zero on error.
} orgos_console_result_t;

// One raw nonblocking IPC operation, including for zero sizes. The kernel
// enforces the 256-byte limit and trusted terminal grant. No splitting,
// retries, echo, newline conversion or NUL termination. Zero progress is
// success; WRITE acceptance does not establish physical delivery.
orgos_console_result_t orgos_console_read(void *buffer, size_t capacity);
orgos_console_result_t orgos_console_write(const void *buffer, size_t length);

// Impossible successful protocol replies return EINVAL/count zero. Input
// or output effects may already have occurred, so an unsuccessful result
// gives no general rollback or safe retry-position guarantee.
