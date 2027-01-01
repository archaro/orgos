#pragma once

#include "process_ref.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum {
  TERMINAL_KERNEL,
  TERMINAL_GRANT_PENDING,
  TERMINAL_APPLICATION,
  TERMINAL_RECLAIM_PENDING
} terminal_state_t;

typedef struct {
  terminal_state_t state;
  unsigned int context_id; // Meaningful only while an association exists.
  uint64_t instance; // Zero in KERNEL; trusted snapshot, not a capability.
  uint64_t transitions; // Editor invalidation observation, modulo 2^64.
} terminal_info_t;

// Kernel-private, core-0 foreground policy. No allocation, input reads or
// presentation. Request success means pending, not granted. Replacing an
// association requires revoke plus completed reclamation first.
bool terminal_request_grant(process_ref_t reference);
// Exact-instance lifetime hooks. Revocation does no RX work. Association
// remains a resource until the existing bounded receive-epoch step finishes.
void terminal_instance_revoke(unsigned int id, uint64_t instance);
bool terminal_instance_reclaimed(unsigned int id, uint64_t instance);
// Call after entry/service/reset/restart and before choosing a consumer.
// At most one UART discard attempt; never retry within this call. Does
// nothing during an execution transition or any foreground service claim.
void terminal_step(void);
terminal_info_t terminal_get_info(void);
// Observational endpoint admission: trusted caller, live instance,
// APPLICATION workload, SYSCALL state and valid owned claim are required.
// Denial performs no cleanup, input discard or ownership mutation.
bool terminal_syscall_authorized(unsigned int caller);
// Enrol under the actual claim; subsequent observation is exact and claim-free.
bool terminal_wait_enrol(process_ref_t process, uint64_t *epoch);
bool terminal_wait_ready(process_ref_t process, uint64_t epoch, bool *ready);
