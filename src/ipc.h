#pragma once

#include <stdbool.h>
#include <stdint.h>

// Kernel-only result, using SYSCALL_* status values; not a user structure.
typedef struct {
  int64_t status;
  uint64_t length;
} ipc_result_t;

// Single foreground service only; caller is trusted, arguments untrusted.
// arguments: endpoint, operation, request VA/length, reply VA/capacity.
// False rejects a missing/wrong claim or invalid kernel output/arguments.
// True returns an ABI result, including recoverable errors. Trusted
// invariants are fatal; no retry or truncation. No completion or EL0 entry.
bool ipc_call(unsigned int caller, const uint64_t arguments[6],
    ipc_result_t *result);
