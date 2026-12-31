#include "ipc_internal.h"
#include "el0_context.h"
#include "application_authority.h"
#include "console_session.h"
#include "ipc_system_codec.h"
#include "syscall_abi.h"
#include "observation_wire.h"

_Static_assert(IPC_SYSTEM_AVAILABLE == OBS_PRESENT,
    "Supervisor observation publication convention");

ipc_result_t ipc_console_supervisor(unsigned int sender, uint64_t op,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  if (op >= IPC_SYSTEM_SUPERVISOR_FAULT ?
      !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,sender) :
      !el0_context_application_claim(sender,NULL))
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
  uint64_t instance = length ? obs_get64(request) : 0;
  if (op >= IPC_SYSTEM_SUPERVISOR_FAULT && !instance)
    return (ipc_result_t){SYSCALL_EINVAL,0};
  uint64_t v[25] = {0};
  uint32_t result = IPC_SYSTEM_AVAILABLE;
  if (op == IPC_SYSTEM_SUPERVISOR) {
    console_supervisor_status_t s;
    console_session_status(&s);
    v[0] = s.automatic;
    v[1] = ipc_supervisor_phase_code(s.phase);
    v[2] = ipc_supervisor_degraded_code(s.degraded);
    v[3] = s.context;
    v[4] = s.instance;
    v[5] = ipc_supervisor_grants_code(s.required_grants);
    v[6] = ipc_supervisor_grants_code(s.assigned_grants);
    v[7] = s.attempts;
    v[8] = s.replacements;
    v[9] = s.terminations;
    v[10] = s.unexpected_total;
    v[11] = s.unexpected_window;
    v[12] = s.short_chain;
    v[13] = s.previous_instance;
    v[14] = ipc_supervisor_outcome_code(s.previous_outcome);
    v[15] = s.previous_exit_valid;
    v[16] = (uint64_t)(int64_t)s.previous_exit_status;
    v[17] = ipc_supervisor_launch_code(s.last_launch);
    v[18] = s.stage_since;
    v[19] = s.admitted_at;
    v[20] = s.running_at;
    v[21] = s.next_start;
    v[22] = s.now;
    v[23] = ipc_supervisor_reclaim_code(s.reclamation);
    v[24] = ipc_supervisor_terminal_code(s.terminal);
  } else {
    console_supervisor_previous_t p;
    if (!console_session_previous(&p)) result = IPC_SYSTEM_ABSENT;
    else if (p.instance != instance) result = IPC_SYSTEM_STALE;
    else if (op == IPC_SYSTEM_SUPERVISOR_PREVIOUS) {
      v[0] = p.context;
      v[1] = p.instance;
      v[2] = ipc_supervisor_outcome_code(p.outcome);
      v[3] = ipc_supervisor_termination_code(p.termination);
      v[4] = ipc_supervisor_completion_code(p.completion);
      v[5] = p.exit_valid;
      v[6] = (uint64_t)(int64_t)p.exit_status;
      v[7] = p.admitted_at;
      v[8] = p.running_at;
      v[9] = p.ended_at;
      v[10] = ipc_supervisor_reclaim_code(p.reclamation);
      v[11] = ipc_supervisor_terminal_code(p.terminal);
      v[12] = ipc_supervisor_launch_code(p.launch_result);
      v[13] = ipc_supervisor_grants_code(p.required_grants);
      v[14] = ipc_supervisor_grants_code(p.assigned_grants);
      v[15] = p.fault_valid;
      v[16] = p.timeout_valid;
      v[17] = ipc_supervisor_context_code(p.context_state);
      v[18] = p.kernel_failures;
    } else if (op == IPC_SYSTEM_SUPERVISOR_FAULT) {
      el0_context_fault_t f;
      if (!console_session_fault(instance,&f)) result = IPC_SYSTEM_ABSENT;
      else {
        v[0]=f.evidence.process.slot;v[1]=f.evidence.process.instance;
        v[2]=f.frame.vector;
        v[3]=f.frame.elr;v[4]=f.frame.sp_el0;v[5]=f.frame.esr;
        v[6]=f.frame.spsr;v[7]=f.far_valid;v[8]=f.far_valid ? f.frame.far : 0;
        v[9]=f.evidence.entry;
      }
    } else {
      el0_context_timeout_t t;
      if (!console_session_timeout(instance,&t)) result = IPC_SYSTEM_ABSENT;
      else {
        v[0]=t.evidence.process.slot;v[1]=t.evidence.process.instance;
        v[2]=t.interrupted.vector;
        v[3]=t.interrupted.elr;v[4]=t.interrupted.sp_el0;
        v[5]=t.interrupted.spsr;v[6]=t.execution.entry;
        v[7]=t.execution.started;v[8]=t.execution.fatal_deadline;
        v[9]=t.execution.irq_at;v[10]=t.continued_at;
        v[11]=t.execution.ended_at;
      }
    }
  }
  obs_publish(reply,size,result,v);
  return (ipc_result_t){SYSCALL_OK,size};
}
