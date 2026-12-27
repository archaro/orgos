#include "ipc_internal.h"
#include "ipc_abi.h"
#include "el0_context.h"
#include "application_authority.h"
#include "console_session.h"
#include "kernel_status.h"
#include "observation_wire.h"
#include "syscall_abi.h"

_Static_assert(IPC_SYSTEM_EVIDENCE_SIZE <= IPC_MAX_REPLY, "Evidence bound");
static void machine(uint64_t *v, const mmu_info_t *m) {
  v[0]=m->id_aa64mmfr0; v[1]=m->sctlr; v[2]=m->tcr;
  v[3]=m->mair; v[4]=m->ttbr0; v[5]=m->ttbr1;
}
static void frame(uint64_t *v, const exception_frame_t *f) {
  for (unsigned int i=0; i<31; i++) v[i]=f->x[i];
  v[31]=f->sp; v[32]=f->elr; v[33]=f->spsr; v[34]=f->esr;
  v[35]=f->far; v[36]=f->vector; v[37]=f->sp_el0;
}
// Explicit scalar codec: no compiler padding, pointers or native struct ABI.
static void encode(uint64_t v[IPC_EVIDENCE_WORDS],
    const execution_evidence_t *e, const exception_frame_t *f) {
  const instruction_evidence_t *i=&e->instruction;
  const mmu_descriptor_info_t *a=&i->actual;
  v[0]=e->owner; v[1]=e->process.slot; v[2]=e->process.instance;
  v[3]=e->entry; v[4]=e->workload;
  v[5]=e->captured | e->stack_valid<<1 | e->continuation_valid<<2 |
      e->finalized<<3 | i->expected<<4 | i->inspected<<5 | i->valid<<6 | e->image_available<<7 |
      e->stack_inspected<<8 | e->stack_mapping_valid<<9;
  for (unsigned int n=0; n<4; n++)
    v[6+n]=obs_get64(e->image.bytes+8*n);
  v[10]=e->root; v[11]=e->stack_pa; v[12]=e->stack_end;
  v[13]=e->data_pa; v[14]=e->data_end;
  v[15]=e->stack.start; v[16]=e->stack.end;
  v[17]=e->writable.start; v[18]=e->writable.end;
  v[19]=e->text.start; v[20]=e->text.end; v[21]=i->expected_pa;
  v[22]=a->virtual_address; v[23]=a->physical_address;
  v[24]=a->l1_descriptor; v[25]=a->l2_descriptor;
  v[26]=a->l3_descriptor; v[27]=a->leaf_descriptor;
  v[28]=a->mapping_size; v[29]=a->level;
  v[30]=a->attr_index; v[31]=a->access_permissions;
  v[32]=a->kind | a->read_only<<2 | a->pxn<<3 | a->uxn<<4 |
      a->access_flag<<5;
  machine(v+33,&e->machine); machine(v+39,&e->returned_machine);
  frame(v+45,f); frame(v+83,&e->continuation);
  const mmu_descriptor_info_t *s=&e->stack_descriptor;
  v[121]=s->virtual_address; v[122]=s->physical_address;
  v[123]=s->l1_descriptor; v[124]=s->l2_descriptor;
  v[125]=s->l3_descriptor; v[126]=s->leaf_descriptor;
  v[127]=s->mapping_size; v[128]=s->level;
  v[129]=s->attr_index; v[130]=s->access_permissions;
  v[131]=s->kind | s->read_only<<2 | s->pxn<<3 | s->uxn<<4 |
      s->access_flag<<5;
  v[132]=e->diagnostic.range.start; v[133]=e->diagnostic.range.end;
  v[134]=e->diagnostic.physical; v[135]=e->diagnostic.executable;
}

ipc_result_t ipc_execution_evidence(unsigned int sender,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  if (!el0_context_application_claim(sender,NULL) ||
      !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,sender))
    return (ipc_result_t){SYSCALL_EACCES,0};
  if (length!=48 || !request) return (ipc_result_t){SYSCALL_EINVAL,0};
  if (capacity<IPC_SYSTEM_EVIDENCE_SIZE)
    return (ipc_result_t){SYSCALL_ENOBUFS,0};
  uint64_t kind=obs_get64(request), index=obs_get64(request+8);
  uint64_t instance=obs_get64(request+16), entry=obs_get64(request+24);
  uint64_t token=obs_get64(request+32), page=obs_get64(request+40);
  if (kind>IPC_EVIDENCE_PREVIOUS_TIMEOUT ||
      (kind==IPC_EVIDENCE_IRQ ? index>=2U : index>=PROCESS_CAPACITY) ||
      page>=IPC_EVIDENCE_PAGES || (kind && (!instance || token)) ||
      (page && (!entry && kind)) || (page && !kind && !token))
    return (ipc_result_t){SYSCALL_EINVAL,0};
  // Foreground copied IPC is serialized. These bounded staging records are
  // overwritten per call and never retain source pointers across requests.
  static union {
    el0_context_fault_t fault;
    el0_context_timeout_t timeout;
    kernel_irq_record_t irq[2];
  } snapshot;
  const execution_evidence_t *e=NULL;
  const exception_frame_t *f=NULL;
  uint64_t actual_token=0;
  uint32_t result=IPC_SYSTEM_AVAILABLE;
  if (kind==IPC_EVIDENCE_IRQ) {
    if (!kernel_irq_read(snapshot.irq)) result=IPC_SYSTEM_UNAVAILABLE;
    else if (!snapshot.irq[index].observed) result=IPC_SYSTEM_ABSENT;
    else {
      e=&snapshot.irq[index].execution; f=&snapshot.irq[index].frame;
      actual_token=snapshot.irq[index].sequence;
    }
  } else if (kind==IPC_EVIDENCE_FAULT || kind==IPC_EVIDENCE_TIMEOUT) {
    el0_context_info_t info;
    if (!el0_context_get_info(index,&info)) result=IPC_SYSTEM_UNAVAILABLE;
    else if (info.instance!=instance) result=IPC_SYSTEM_STALE;
    else if (kind==IPC_EVIDENCE_FAULT &&
        el0_context_get_fault((process_ref_t){index,instance},&snapshot.fault)) {
      e=&snapshot.fault.evidence; f=&snapshot.fault.frame;
    } else if (kind==IPC_EVIDENCE_TIMEOUT &&
        el0_context_get_timeout((process_ref_t){index,instance},&snapshot.timeout)) {
      e=&snapshot.timeout.evidence; f=&snapshot.timeout.interrupted;
    } else result=IPC_SYSTEM_ABSENT;
  } else {
    console_supervisor_previous_t previous;
    if (!console_session_previous(&previous)) result=IPC_SYSTEM_ABSENT;
    else if (previous.instance!=instance || previous.context!=index)
      result=IPC_SYSTEM_STALE;
    else if (kind==IPC_EVIDENCE_PREVIOUS_FAULT &&
        console_session_fault(instance,&snapshot.fault)) {
      e=&snapshot.fault.evidence; f=&snapshot.fault.frame;
    } else if (kind==IPC_EVIDENCE_PREVIOUS_TIMEOUT &&
        console_session_timeout(instance,&snapshot.timeout)) {
      e=&snapshot.timeout.evidence; f=&snapshot.timeout.interrupted;
    } else result=IPC_SYSTEM_ABSENT;
  }
  uint64_t v[31]={0};
  if (e && ((entry && entry!=e->entry) || (token && token!=actual_token) ||
      (!kind && instance && instance!=e->process.instance) ||
      (kind && (e->owner!=EXECUTION_OWNER_PROCESS ||
       e->process.instance!=instance || e->process.slot!=index))))
    result=IPC_SYSTEM_STALE;
  if (result==IPC_SYSTEM_AVAILABLE && (!e || !f || !e->captured))
    result=IPC_SYSTEM_UNAVAILABLE;
  if (result==IPC_SYSTEM_AVAILABLE && e) {
    uint64_t words[IPC_EVIDENCE_WORDS]={0};
    encode(words,e,f);
    v[0]=kind; v[1]=index; v[2]=e->process.instance; v[3]=e->entry;
    v[4]=actual_token; v[5]=page;
    for (unsigned int n=0; n<IPC_EVIDENCE_PAGE_WORDS; n++)
      v[6+n]=words[page*IPC_EVIDENCE_PAGE_WORDS+n];
  }
  obs_publish(reply,IPC_SYSTEM_EVIDENCE_SIZE,result,v);
  return (ipc_result_t){SYSCALL_OK,IPC_SYSTEM_EVIDENCE_SIZE};
}
