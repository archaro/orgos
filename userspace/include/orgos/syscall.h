// SPDX-License-Identifier: MIT
#pragma once

#include <orgos/runtime.h>

typedef struct {
  orgos_status_t status;
  uint64_t context_id; // Meaningful on SYSCALL_OK; zero is a valid ID.
} orgos_context_result_t;

orgos_status_t orgos_nop(void);
orgos_context_result_t orgos_get_context_id(void);
