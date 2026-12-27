#pragma once

// Private static endpoint/transport boundary. Never included by EL0 code.
// Diagnostic tables are kernel-only and cannot be selected through the ABI.
#include <stddef.h>
#include "ipc.h"

typedef ipc_result_t (*ipc_handler_t)(unsigned int sender,
    uint64_t operation, const unsigned char *request, size_t length,
    unsigned char *reply, size_t capacity);

typedef struct {
  uint64_t identifier;
  bool enabled; // Private diagnostic deny rows; never a process-slot mask.
  ipc_handler_t handle;
} ipc_endpoint_t;

extern const ipc_endpoint_t ipc_endpoints[];
extern const size_t ipc_endpoint_count;
ipc_result_t ipc_memory(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);
const ipc_endpoint_t *ipc_endpoint_lookup(const ipc_endpoint_t *table,
    size_t count, uint64_t identifier);
ipc_result_t ipc_echo(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);
ipc_result_t ipc_console(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);
ipc_result_t ipc_time(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);
ipc_result_t ipc_usb(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

typedef enum {
  IPC_INVARIANT_NONE,
  IPC_INVARIANT_NESTED,
  IPC_INVARIANT_COPY_IN,
  IPC_INVARIANT_STATUS,
  IPC_INVARIANT_LENGTH,
  IPC_INVARIANT_COPY_OUT
} ipc_invariant_t;

typedef struct {
  ipc_result_t result;
  ipc_invariant_t invariant;
  unsigned int invocations; // Per-transfer observation at the dispatch site.
} ipc_outcome_t;

// Same transport for real endpoints and private diagnostic fixtures.
// ALWAYS enforces claimed foreground ownership, including for fixtures.
// Invariant outcomes publish no reply; the production wrapper panics.
bool ipc_transfer(unsigned int caller, const uint64_t arguments[6],
    const ipc_endpoint_t *table, size_t count, ipc_outcome_t *outcome);

ipc_result_t ipc_system(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

ipc_result_t ipc_usb_observation(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

ipc_result_t ipc_usb_service(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

ipc_result_t ipc_midi_observation(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

ipc_result_t ipc_midi_policy(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);
ipc_result_t ipc_system_msi_policy(unsigned int sender,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

ipc_result_t ipc_usb_requests(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

ipc_result_t ipc_midi_ports(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

ipc_result_t ipc_midi_io(unsigned int sender,uint64_t operation,
    const unsigned char *request,size_t length,unsigned char *reply,size_t capacity);

// Read-only supervisor observations, dispatched within endpoint 6.
ipc_result_t ipc_console_supervisor(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

ipc_result_t ipc_execution_evidence(unsigned int sender,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity);

ipc_result_t ipc_process_observation(unsigned int sender,uint64_t operation,
    const unsigned char *request,size_t length,unsigned char *reply,size_t capacity);
