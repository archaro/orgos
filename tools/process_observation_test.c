// Test-only access to the production snapshot boundary. An ownership failure
// can intentionally prevent new EL0 entries, so do not bypass entry audits to
// manufacture an IPC claim for a poisoned address-space registry.
#include "../src/ipc_process.c"
uint32_t native_process_observation(uint64_t operation,process_ref_t reference,
    uint64_t *values) {
  el0_context_info_t info;
  if (!el0_context_get_info(reference.slot,&info)) return IPC_SYSTEM_UNAVAILABLE;
  if (info.instance!=reference.instance) return IPC_SYSTEM_STALE;
  return observe(operation,reference.slot,&info,values);
}
