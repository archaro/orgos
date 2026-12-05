// SPDX-License-Identifier: MIT
#pragma once

#include <stddef.h>
#include <orgos/runtime.h>
#include <ipc_abi.h>

typedef struct {
  orgos_status_t status;
  size_t length; // Zero on error, under the existing syscall ABI.
} orgos_ipc_result_t;

// Empty buffers transmit VA zero, irrespective of the ignored pointer.
// Nonempty values are passed unchanged for authoritative kernel checks.
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t request_length,
    void *reply, size_t reply_capacity);
