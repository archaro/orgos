#include "ipc_internal.h"
#include "ipc_application.h"
#include "memory_observation_authority.h"
#include "console_session.h"
#include "syscall_abi.h"
#include "string.h"

static uint64_t get64(const unsigned char *p) {
  uint64_t n = 0;
  for (unsigned int i = 0; i < 8; i++) n |= (uint64_t)p[i] << (8*i);
  return n;
}
static void put64(unsigned char *p, uint64_t n) {
  for (unsigned int i = 0; i < 8; i++) p[i] = n >> (8*i);
}
ipc_result_t ipc_console_supervisor(unsigned int sender, uint64_t op,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  if (!ipc_application_eligible(sender) ||
      (op >= IPC_SYSTEM_SUPERVISOR_FAULT &&
       !memory_observation_authority_authorized(sender)))
    return (ipc_result_t){SYSCALL_EACCES,0};
  size_t size;
  switch (op) {
    case IPC_SYSTEM_SUPERVISOR: size = IPC_SYSTEM_SUPERVISOR_SIZE; break;
    case IPC_SYSTEM_SUPERVISOR_PREVIOUS:
      size = IPC_SYSTEM_SUPERVISOR_PREVIOUS_SIZE; break;
    case IPC_SYSTEM_SUPERVISOR_FAULT:
      size = IPC_SYSTEM_SUPERVISOR_FAULT_SIZE; break;
    case IPC_SYSTEM_SUPERVISOR_TIMEOUT:
      size = IPC_SYSTEM_SUPERVISOR_TIMEOUT_SIZE; break;
    default: return (ipc_result_t){SYSCALL_ENOSYS,0};
  }
  if (length != (op == IPC_SYSTEM_SUPERVISOR ? 0U : 8U) ||
      (length && !request)) return (ipc_result_t){SYSCALL_EINVAL,0};
  if (capacity < size) return (ipc_result_t){SYSCALL_ENOBUFS,0};
  uint64_t instance = length ? get64(request) : 0;
  if (op >= IPC_SYSTEM_SUPERVISOR_FAULT && !instance)
    return (ipc_result_t){SYSCALL_EINVAL,0};
  uint64_t v[26] = {0};
  uint32_t result = IPC_SYSTEM_AVAILABLE;
  if (op == IPC_SYSTEM_SUPERVISOR) {
    console_supervisor_status_t s;
    console_session_status(&s);
    v[0] = s.automatic;
    v[1] = s.recovery;
    v[2] = s.phase;
    v[3] = s.degraded;
    v[4] = s.context;
    v[5] = s.instance;
    v[6] = s.required_grants;
    v[7] = s.assigned_grants;
    v[8] = s.attempts;
    v[9] = s.replacements;
    v[10] = s.terminations;
    v[11] = s.unexpected_total;
    v[12] = s.unexpected_window;
    v[13] = s.short_chain;
    v[14] = s.previous_instance;
    v[15] = s.previous_outcome;
    v[16] = s.previous_exit_valid;
    v[17] = (uint64_t)(int64_t)s.previous_exit_status;
    v[18] = s.last_launch;
    v[19] = s.stage_since;
    v[20] = s.admitted_at;
    v[21] = s.running_at;
    v[22] = s.next_start;
    v[23] = s.now;
    v[24] = s.reclamation;
    v[25] = s.terminal;
  } else {
    console_supervisor_previous_t p;
    if (!console_session_previous(&p)) result = IPC_SYSTEM_ABSENT;
    else if (p.instance != instance) result = IPC_SYSTEM_STALE;
    else if (op == IPC_SYSTEM_SUPERVISOR_PREVIOUS) {
      v[0] = p.context;
      v[1] = p.instance;
      v[2] = p.outcome;
      v[3] = p.termination;
      v[4] = p.completion;
      v[5] = p.exit_valid;
      v[6] = (uint64_t)(int64_t)p.exit_status;
      v[7] = p.admitted_at;
      v[8] = p.running_at;
      v[9] = p.ended_at;
      v[10] = p.reclamation;
      v[11] = p.terminal;
      v[12] = p.launch_result;
      v[13] = p.required_grants;
      v[14] = p.assigned_grants;
      v[15] = p.fault_valid;
      v[16] = p.timeout_valid;
      v[17] = p.context_state;
      v[18] = p.kernel_failures;
    } else if (op == IPC_SYSTEM_SUPERVISOR_FAULT) {
      el0_context_fault_t f;
      if (!console_session_fault(instance,&f)) result = IPC_SYSTEM_ABSENT;
      else {
        v[0]=p.context;v[1]=instance;v[2]=f.frame.vector;
        v[3]=f.frame.elr;v[4]=f.frame.sp_el0;v[5]=f.frame.esr;
        v[6]=f.frame.spsr;v[7]=f.far_valid;v[8]=f.far_valid ? f.frame.far : 0;
      }
    } else {
      el0_context_timeout_t t;
      if (!console_session_timeout(instance,&t)) result = IPC_SYSTEM_ABSENT;
      else {
        v[0]=p.context;v[1]=instance;v[2]=t.interrupted.vector;
        v[3]=t.interrupted.elr;v[4]=t.interrupted.sp_el0;
        v[5]=t.interrupted.spsr;v[6]=t.execution.entry;
        v[7]=t.execution.started;v[8]=t.execution.deadline;
        v[9]=t.execution.irq_at;v[10]=t.continued_at;
      }
    }
  }
  memset(reply,0,size);
  put64(reply,result);
  if (result == IPC_SYSTEM_AVAILABLE)
    for (size_t i=0;i<(size-8)/8;i++) put64(reply+8+i*8,v[i]);
  return (ipc_result_t){SYSCALL_OK,size};
}
