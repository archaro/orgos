#include "ipc_internal.h"
#include "ipc_abi.h"
#include "console_abi.h"
#include "time_abi.h"
#include "usb_abi.h"
#include "memory_abi.h"
#include "system_abi.h"
#include "midi_abi.h"

const ipc_endpoint_t ipc_endpoints[] = {
  {IPC_ENDPOINT_ECHO, true, ipc_echo},
  {IPC_ENDPOINT_CONSOLE, true, ipc_console},
  {IPC_ENDPOINT_TIME, true, ipc_time},
  {IPC_ENDPOINT_USB, true, ipc_usb_service},
  {IPC_ENDPOINT_MEMORY, true, ipc_memory},
  {IPC_ENDPOINT_SYSTEM, true, ipc_system},
  {IPC_ENDPOINT_MIDI, true, ipc_midi_observation}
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
