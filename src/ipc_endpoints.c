#include "process_limits.h"
#include "ipc_internal.h"
#include "ipc_abi.h"
#include "console_abi.h"
#include "time_abi.h"
#include "usb_abi.h"
#include "memory_abi.h"
#include "system_abi.h"
#include "midi_abi.h"
#include "el0_layout.h"

const ipc_endpoint_t ipc_endpoints[] = {
  {IPC_ENDPOINT_ECHO, (1U << 0) | (1U << 1), ipc_echo},
  {IPC_ENDPOINT_CONSOLE, (1U << 0) | (1U << 1), ipc_console},
  {IPC_ENDPOINT_TIME, (1U << 0) | (1U << 1), ipc_time},
  {IPC_ENDPOINT_USB, (1U << 0) | (1U << 1), ipc_usb_service},
  {IPC_ENDPOINT_MEMORY, (1U << 0) | (1U << 1), ipc_memory},
  {IPC_ENDPOINT_SYSTEM, (1U << 0) | (1U << 1), ipc_system},
  {IPC_ENDPOINT_MIDI, (1U << 0) | (1U << 1), ipc_midi_observation}
};
const size_t ipc_endpoint_count =
    sizeof(ipc_endpoints) / sizeof(ipc_endpoints[0]);

const ipc_endpoint_t *ipc_endpoint_lookup(const ipc_endpoint_t *table,
    size_t count, uint64_t identifier) {
  // Zero is reserved even for internal tables. Never narrow a selector.
  if (identifier == IPC_ENDPOINT_INVALID)
    return NULL;
  for (size_t i = 0; i < count; i++) {
    if (table[i].identifier == identifier)
      return &table[i];
  }
  return NULL;
}

bool ipc_endpoint_admits(const ipc_endpoint_t *endpoint,
    unsigned int sender) {
  return endpoint && sender < EL0_CONTEXT_COUNT &&
      (endpoint->sender_mask & (1U << sender)) != 0;
}
