#include <orgos/syscall.h>
#include "internal.h"

orgos_status_t orgos_nop(void) {
  return orgos_syscall_raw(SYSCALL_NOP, 0, 0, 0, 0, 0, 0).status;
}
orgos_status_t orgos_yield(void) { return orgos_nop(); }
orgos_status_t orgos_sleep_until(uint64_t deadline_us) {
  return orgos_syscall_raw(SYSCALL_SLEEP_UNTIL,deadline_us,0,0,0,0,0).status;
}
orgos_wait_result_t orgos_wait(const orgos_wait_t *wait) {
  if (!wait) return (orgos_wait_result_t){SYSCALL_EINVAL,0};
  orgos_syscall_result_t r=orgos_syscall_raw(SYSCALL_WAIT,wait->events,
      wait->midi_resource,wait->deadline_us,0,0,0);
  if (!r.status && (!r.result || (r.result & ~SYSCALL_WAIT_RESULTS) ||
      ((r.result & SYSCALL_WAIT_SELECTION) & ~wait->events) ||
      ((r.result & SYSCALL_WAIT_TERMINAL_LOST) && !(wait->events & SYSCALL_WAIT_TERMINAL)) ||
      ((r.result & SYSCALL_WAIT_MIDI_FAILED) && !(wait->events & SYSCALL_WAIT_MIDI))))
    return (orgos_wait_result_t){SYSCALL_EFAULT,0};
  return (orgos_wait_result_t){r.status,r.status ? 0 : r.result};
}

orgos_context_result_t orgos_get_context_id(void) {
  orgos_syscall_result_t r = orgos_syscall_raw(
      SYSCALL_GET_CONTEXT_ID, 0, 0, 0, 0, 0, 0);
  return (orgos_context_result_t){r.status, r.status == SYSCALL_OK ? r.result : 0};
}

_Noreturn void orgos_exit(int status) {
  orgos_syscall_raw(SYSCALL_EXIT, (uint64_t)(int64_t)status, 0, 0, 0, 0, 0);
  __builtin_trap(); // Valid application EXIT cannot return to this instruction.
}
