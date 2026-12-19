#pragma once
#include <orgos/runtime.h>
#include <stdbool.h>
#include <stddef.h>
#include <observation_abi.h>
// Call status and a successful observation's availability are independent.
typedef struct {
  orgos_status_t status;
  bool bad_reply;
} orgos_observation_call_t;
