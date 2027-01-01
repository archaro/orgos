#include "ipc_internal.h"
#include "el0_context.h"
#include "application_authority.h"
#include "application.build.h"
#include "el0_context_diag.h"
#include "development_config.h"
#include "observation_wire.h"
#include "system_abi.h"
#include "syscall_abi.h"
#include "ipc_abi.h"

_Static_assert(APPLICATION_CATALOGUE_CAPACITY==IPC_SYSTEM_CATALOGUE_CAPACITY, "Catalogue protocol capacity");
_Static_assert(IPC_SYSTEM_PROCESS_TABLE>IPC_SYSTEM_EVIDENCE, "Distinct observation operations");
_Static_assert(IPC_SYSTEM_APPLICATION_SIZE<=IPC_MAX_REPLY, "Catalogue reply bound");
_Static_assert(IPC_SYSTEM_PROCESS_SIZE<=IPC_MAX_REPLY, "Process reply bound");
_Static_assert(IPC_SYSTEM_PROCESS_MAPPING_SIZE<=IPC_MAX_REPLY, "Mapping reply bound");

// Private enums are translated explicitly; no native structure/frame escapes.
static uint64_t state(el0_context_state_t n) {
  switch (n) {
    case EL0_CONTEXT_EMPTY: return 0;
    case EL0_CONTEXT_READY: return 1;
    case EL0_CONTEXT_RUNNING: return 2;
    case EL0_CONTEXT_YIELDED: return 3;
    case EL0_CONTEXT_EXITED: return 4;
    case EL0_CONTEXT_FAULTED: return 5;
    case EL0_CONTEXT_SYSCALL: return 6;
    case EL0_CONTEXT_INTERRUPTED: return 7;
    case EL0_CONTEXT_QUARANTINED: return 8;
    case EL0_CONTEXT_STAGED: return IPC_SYSTEM_PROCESS_STAGED;
    case EL0_CONTEXT_BLOCKED: return IPC_SYSTEM_PROCESS_BLOCKED;
  }
  return UINT64_MAX;
}
static uint64_t workload(el0_workload_t n) {
  switch (n) {
    case EL0_WORKLOAD_NONE: return 0;
    case EL0_WORKLOAD_DIAGNOSTIC: return 1;
    case EL0_WORKLOAD_APPLICATION: return 2;
  }
  return UINT64_MAX;
}
static uint64_t lifetime(el0_instance_state_t n) {
  switch (n) {
    case EL0_INSTANCE_NONE: return 0;
    case EL0_INSTANCE_LIVE: return 1;
    case EL0_INSTANCE_TERMINATED: return 2;
  }
  return UINT64_MAX;
}
static uint64_t reclaim(instance_reclaim_state_t n) {
  switch (n) {
    case INSTANCE_RECLAIM_NONE: return 0;
    case INSTANCE_RECLAIM_PENDING: return 1;
    case INSTANCE_RECLAIM_BLOCKED: return 2;
    case INSTANCE_RECLAIM_COMPLETE: return 3;
  }
  return UINT64_MAX;
}
static uint64_t termination(el0_termination_t n) {
  switch (n) {
    case EL0_TERMINATION_NONE: return 0;
    case EL0_TERMINATION_EXIT: return 1;
    case EL0_TERMINATION_FAULT: return 2;
    case EL0_TERMINATION_TRUSTED: return 3;
    case EL0_TERMINATION_EXECUTION_TIMEOUT: return 4;
  }
  return UINT64_MAX;
}
static uint64_t completion(el0_completion_reason_t n) {
  switch (n) {
    case EL0_COMPLETION_NONE: return 0;
    case EL0_COMPLETION_DIAGNOSTIC: return 1;
    case EL0_COMPLETION_APPLICATION_EXIT: return 2;
  }
  return UINT64_MAX;
}

static uint32_t observe(uint64_t operation,uint32_t index,
    const el0_context_info_t *context,uint64_t *v) {
  switch (operation) {
    case IPC_SYSTEM_PROCESS_TABLE: {
      v[0]=PROCESS_CAPACITY;
      for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
        el0_context_info_t info;
        if (!el0_context_get_info(n,&info)) return IPC_SYSTEM_UNAVAILABLE;
        if (info.state==EL0_CONTEXT_EMPTY && !info.instance) v[2]++;
        else v[1]++;
      }
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PROCESS_SLOT: {
      if (index==PROCESS_CAPACITY) return IPC_SYSTEM_END;
      el0_context_info_t info;
      if (!el0_context_get_info(index,&info)) return IPC_SYSTEM_UNAVAILABLE;
      if (!info.instance && info.state==EL0_CONTEXT_EMPTY) return IPC_SYSTEM_ABSENT;
      v[0]=index; v[1]=info.instance; v[2]=state(info.state);
      v[3]=el0_context_info_allocated(&info); v[4]=info.space_corrupt;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_CATALOGUE:
      v[0]=application_catalogue_count();
      if (!v[0]) return IPC_SYSTEM_UNAVAILABLE;
      v[1]=APPLICATION_CATALOGUE_CAPACITY;
      v[2]=APPLICATION_BOOT_CONSOLE ? APPLICATION_CONSOLE : 0;
      return IPC_SYSTEM_AVAILABLE;
    case IPC_SYSTEM_APPLICATION: {
      unsigned int count=application_catalogue_count();
      if (!count) return IPC_SYSTEM_UNAVAILABLE;
      if (index>count) return IPC_SYSTEM_UNAVAILABLE;
      if (index==count) return IPC_SYSTEM_END;
      const application_t *a=application_catalogue_at(index);
      if (!a || !application_image_valid(&a->image)) return IPC_SYSTEM_UNAVAILABLE;
      const application_image_t *i=&a->image;
      v[0]=index; v[1]=a->selector;
      v[2]=APPLICATION_BOOT_CONSOLE && a->selector==APPLICATION_CONSOLE;
      // Names are canonical bounded catalogue strings, padded to 16 bytes.
      unsigned char name[IPC_SYSTEM_APPLICATION_NAME_BYTES]={0};
      for (unsigned int n=0;n<sizeof(name)-1 && a->name[n];n++) name[n]=a->name[n];
      v[3]=obs_get64(name); v[4]=obs_get64(name+8);
      for (unsigned int n=0;n<4;n++) v[5+n]=obs_get64(i->identity.bytes+8*n);
      v[9]=i->entry; v[10]=i->payload_size;
      v[11]=i->text.start; v[12]=i->text.end-i->text.start;
      v[13]=i->text.mapping_end-i->text.start;
      v[14]=i->constants.start; v[15]=i->constants.end-i->constants.start;
      v[16]=i->constants.mapping_end-i->constants.start;
      v[17]=i->data_start; v[18]=i->data_size;
      v[19]=i->bss.start; v[20]=i->bss.end-i->bss.start;
      v[21]=i->writable.start; v[22]=i->writable.end-i->writable.start;
      v[23]=i->stack.start; v[24]=i->stack.end-i->stack.start;
      // Four reserved words remain zero.
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PROCESS: {
      const el0_context_info_t *i = context;
      v[0] = index; // id
      v[1] = i->instance; // instance
      v[2] = state(i->state); // state
      v[3] = workload(i->workload); // workload
      v[4] = lifetime(i->lifetime); // lifetime
      v[5] = reclaim(i->reclamation); // reclamation
      v[6] = termination(i->termination); // termination
      v[7] = completion(i->completion_reason); // completion
      v[8] = i->completion_reason == EL0_COMPLETION_APPLICATION_EXIT ? (uint32_t)i->exit_status : 0; // exit_status
      v[9] = i->resumptions; // resumptions
      v[10] = i->yields; // yields
      v[11] = i->workload == EL0_WORKLOAD_APPLICATION && el0_context_instance_live(index, i->instance); // live_application
      const user_space_t *space=el0_context_space((process_ref_t){index,i->instance});
      const application_t *a=space ? application_image_owner(space->image) : NULL;
      v[12]=a ? a->selector : 0; v[13]=a!=NULL;
      v[14]=el0_context_info_allocated(i); v[15]=i->space_corrupt;
      v[16]=el0_context_info_switch_valid(i); v[17]=i->kernel_failures; v[18]=i->result;
      if (a) for (unsigned int n=0;n<4;n++) v[19+n]=obs_get64(a->image.identity.bytes+8*n);
      switch (i->execution.policy) {
        case EXECUTION_ORDINARY: v[23]=IPC_SYSTEM_POLICY_ORDINARY; break;
        case EXECUTION_SUPERVISED: v[23]=IPC_SYSTEM_POLICY_SUPERVISED; break;
        case EXECUTION_FATAL_DIAGNOSTIC: v[23]=IPC_SYSTEM_POLICY_FATAL_DIAGNOSTIC; break;
        default: return IPC_SYSTEM_UNAVAILABLE;
      }
      v[24]=i->execution.preemptions; v[25]=i->execution.ticks;
      v[26]=i->execution.remaining; v[27]=i->execution.timeouts;
      switch (i->wait_kind) {
        case EL0_WAIT_NONE: v[28]=IPC_SYSTEM_WAIT_NONE; break;
        case EL0_WAIT_DEADLINE: v[28]=IPC_SYSTEM_WAIT_DEADLINE; break;
        case EL0_WAIT_EVENTS: v[28]=IPC_SYSTEM_WAIT_EVENTS; break;
        default: return IPC_SYSTEM_UNAVAILABLE;
      }
      v[29]=i->wait_deadline;
      v[28]|=i->wait_events<<32; v[30]=i->wait_blocks;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PROCESS_MAPPING: {
      const el0_context_info_t *i = context;
      if (!el0_context_space((process_ref_t){index,i->instance}))
        return IPC_SYSTEM_UNAVAILABLE;
      v[0] = index; // id
      v[1] = i->instance; // instance
      v[2] = i->virtual_stack; // virtual_stack
      v[3] = i->physical_stack; // physical_stack
      v[4] = i->physical_data; // physical_data
      v[5] = i->address_space_root; // root
      v[6] = i->stack_mapping.checked; // stack_checked
      v[7] = i->stack_mapping.valid; // stack_valid
      v[8] = i->stack_mapping.read_physical; // read_pa
      v[9] = i->stack_mapping.write_physical; // write_pa
      v[10] = el0_context_info_switch_valid(i); // space_ok
      v[11] = i->entered_root; // entered_root
      v[12] = i->trapped_root; // trapped_root
      v[13] = i->restored_root; // restored_root
      v[14] = i->kernel_failures; // kernel_failures
      v[15] = i->result; // result
      v[16] = i->expected_daif; // expected_daif
      v[17] = i->resumptions != 0; // switch_checked
      v[18] = el0_context_info_allocated(i);
      v[19] = i->space_corrupt;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PROCESS_FAULT: {
      el0_context_fault_t f;
      if (!el0_context_get_fault((process_ref_t){index, context->instance},
          &f)) return IPC_SYSTEM_ABSENT;
      if (!f.evidence.captured || f.evidence.process.slot!=index ||
          f.evidence.process.instance!=context->instance) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = f.evidence.process.slot; // id
      v[1] = f.evidence.process.instance; // instance
      v[2] = f.far_valid; // far_valid
      v[3] = f.frame.elr; // pc
      v[4] = f.frame.sp; // sp
      v[5] = f.frame.esr; // esr
      v[6] = f.frame.spsr; // pstate
      v[7] = f.far_valid ? f.frame.far : 0; // far
      v[8] = (f.frame.esr >> 26) & 63U; // ec
      v[9] = f.evidence.entry;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PROCESS_TIMEOUT: {
      el0_context_timeout_t t;
      if (!el0_context_get_timeout((process_ref_t){index, context->instance},
          &t)) return IPC_SYSTEM_ABSENT;
      if (!t.evidence.captured || t.evidence.process.slot!=index ||
          t.evidence.process.instance!=context->instance) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = t.evidence.process.slot; // id
      v[1] = t.evidence.process.instance; // instance
      v[2] = t.interrupted.elr; // pc
      v[3] = t.interrupted.sp_el0; // sp
      v[4] = t.interrupted.spsr; // pstate
      v[5] = t.execution.entry; // entry
      v[6] = t.execution.started; // started
      v[7] = t.execution.fatal_deadline; // Fatal budget deadline, not quantum comparator.
      v[8] = t.execution.irq_at; // irq_at
      v[9] = t.continued_at; // continued_at
      v[10]=t.execution.ended_at; v[11]=t.interrupted.vector;
      return IPC_SYSTEM_AVAILABLE;
    }
    case IPC_SYSTEM_PROCESS_DIAGNOSTIC: {
#if ORGOS_DEVELOPMENT
      el0_context_diag_info_t d;
      if (!el0_context_diag_get_info(index, &d)) return IPC_SYSTEM_UNAVAILABLE;
      v[0] = index; // id
      v[1] = context->instance; // instance
      v[2] = d.applicable; // applicable
      v[3] = d.context_failures; // context_failures
      v[4] = d.stack_ok; // stack_ok
      v[5] = d.passed; // passed
      v[6] = d.fault_test; // fault_test
      v[7] = d.fault_test_passed; // fault_passed
      v[8] = d.cross_stack_test; // cross_test
      v[9] = d.own_alias_test; // alias_test
      return IPC_SYSTEM_AVAILABLE;
#else
      if (context->workload != EL0_WORKLOAD_APPLICATION)
        return IPC_SYSTEM_UNAVAILABLE;
      v[0] = index;
      v[1] = context->instance;
      for (unsigned int i = 2; i < 10; i++) v[i] = 0;
      return IPC_SYSTEM_AVAILABLE; // Ordinary applications: not applicable.
#endif
    }
  }
  return IPC_SYSTEM_UNAVAILABLE;
}
ipc_result_t ipc_process_observation(unsigned int sender,uint64_t operation,
    const unsigned char *request,size_t length,unsigned char *reply,size_t capacity) {
  size_t expected,size;
  unsigned int access;
  switch (operation) {
    case IPC_SYSTEM_PROCESS_TABLE: expected=0;
      size=IPC_SYSTEM_PROCESS_TABLE_SIZE; access=0; break;
    case IPC_SYSTEM_PROCESS_SLOT: expected=8;
      size=IPC_SYSTEM_PROCESS_SLOT_SIZE; access=0; break;
    case IPC_SYSTEM_CATALOGUE: expected=0;
      size=IPC_SYSTEM_CATALOGUE_SIZE; access=0; break;
    case IPC_SYSTEM_APPLICATION: expected=8;
      size=IPC_SYSTEM_APPLICATION_SIZE; access=0; break;
    case IPC_SYSTEM_PROCESS: expected = 16;
      size = IPC_SYSTEM_PROCESS_SIZE; access = 0; break;
    case IPC_SYSTEM_PROCESS_MAPPING: expected = 16;
      size = IPC_SYSTEM_PROCESS_MAPPING_SIZE; access = 1; break;
    case IPC_SYSTEM_PROCESS_FAULT: expected = 16;
      size = IPC_SYSTEM_PROCESS_FAULT_SIZE; access = 1; break;
    case IPC_SYSTEM_PROCESS_TIMEOUT: expected = 16;
      size = IPC_SYSTEM_PROCESS_TIMEOUT_SIZE; access = 1; break;
    case IPC_SYSTEM_PROCESS_DIAGNOSTIC: expected = 16;
      size = IPC_SYSTEM_PROCESS_DIAGNOSTIC_SIZE; access = 1; break;
    default: return (ipc_result_t){el0_context_application_claim(sender,NULL) ?
        SYSCALL_ENOSYS : SYSCALL_EACCES,0};
  }
  if (access ? !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,sender) :
      !el0_context_application_claim(sender,NULL))
    return (ipc_result_t){SYSCALL_EACCES,0};
  if (length!=expected || (expected && (!request || obs_get32(request+4))))
    return (ipc_result_t){SYSCALL_EINVAL,0};
  if (capacity<size) return (ipc_result_t){SYSCALL_ENOBUFS,0};
  uint32_t index=expected ? obs_get32(request) : 0;
  bool exact=operation>=IPC_SYSTEM_PROCESS && operation<=IPC_SYSTEM_PROCESS_DIAGNOSTIC;
  if ((exact && (index>=PROCESS_CAPACITY || !obs_get64(request+8))) ||
      (operation==IPC_SYSTEM_PROCESS_SLOT && index>PROCESS_CAPACITY) ||
      (operation==IPC_SYSTEM_APPLICATION && index>application_catalogue_count()))
    return (ipc_result_t){SYSCALL_EINVAL,0};
  el0_context_info_t info={0};
  uint32_t result=IPC_SYSTEM_AVAILABLE;
  if (exact) {
    if (!el0_context_get_info(index,&info)) result=IPC_SYSTEM_UNAVAILABLE;
    else if (info.instance!=obs_get64(request+8)) result=IPC_SYSTEM_STALE;
  }
  uint64_t values[(IPC_MAX_REPLY-8)/8]={0};
  if (result==IPC_SYSTEM_AVAILABLE) result=observe(operation,index,&info,values);
  obs_publish(reply,size,result,values);
  return (ipc_result_t){SYSCALL_OK,size};
}
