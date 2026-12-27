#include "process_reference_model.h"
// Fixed context coordinator; model entry hardware, preserve real peer checks.
#include <assert.h>
// This diagnostic-coordinator model never owns an APPLICATION service claim.
bool el0_context_syscall_owned(unsigned int id) { (void)id; return false; }
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "el0_context_diag.h"
#include "el0_diag_support.h"
#include "application_image.h"
#include "console_output.h"
#include "development_procedures.h"

static el0_context_diag_info_t slots[2];
static exception_frame_t frames[2];
static unsigned char stacks[2][EL0_STACK_BYTES], data[2][EL0_APP_DATA_BYTES];
static unsigned int variant[2], entries[2], starts, resets;
static bool idle = true, corrupt, replace_during_entry;
static char output[8192]; static size_t used;
void console_printf(const char *format, ...) {
  va_list args;va_start(args,format);
  used+=vsnprintf(output+used,sizeof(output)-used,format,args);va_end(args);
  assert(used<sizeof(output));
}
void console_puts(const char *s) {console_printf("%s",s);}
bool el0_diag_idle_ready(void) {return idle;}
bool el0_diag_contexts_empty(void) {
  return slots[0].execution.state==EL0_CONTEXT_EMPTY &&
      slots[1].execution.state==EL0_CONTEXT_EMPTY;
}
bool el0_diag_same_context(const el0_context_info_t *a,const el0_context_info_t *b) {
  return !memcmp(a,b,sizeof(*a));
}
const user_space_t *el0_context_slot_space(unsigned int id) {
  static user_space_t descriptions[2];
  if (id>=2 || slots[id].execution.state==EL0_CONTEXT_EMPTY) return NULL;
  descriptions[id].stack.alias=stacks[id];
  descriptions[id].writable.alias=data[id];
  return &descriptions[id];
}
bool el0_context_diag_create(unsigned int id,const application_t *application,
    el0_context_diag_variant_t
    v, process_ref_t *created) {
  (void)application;
  assert(id<2 && slots[id].execution.state==EL0_CONTEXT_EMPTY);
  variant[id]=v;entries[id]=0;starts++;
  slots[id]=(el0_context_diag_info_t){.applicable=true,
    .execution={.state=EL0_CONTEXT_READY,.instance=starts}};
  if (created) *created=(process_ref_t){id,starts};
  memset(stacks[id],0x15+id,sizeof(stacks[id]));
  memset(data[id],0x35+id,sizeof(data[id]));return true;
}
bool el0_context_diag_resume(process_ref_t reference) {
  unsigned int id = reference.slot;
  if (!el0_context_associated(reference)) return false;
  entries[id]++;
  frames[id].x[0]++; slots[id].execution.resumptions++;
  if (variant[id]!=EL0_CONTEXT_DIAG_NORMAL && entries[id]==2) {
    slots[id].execution.state=EL0_CONTEXT_FAULTED;
    slots[id].fault_test_passed=true;
    if (corrupt) data[1-id][EL0_APP_DATA_BYTES-1]^=1;
  } else if (entries[id]==EL0_CONTEXT_SLICES) {
    slots[id].execution.state=EL0_CONTEXT_EXITED;slots[id].passed=true;
  } else slots[id].execution.state=EL0_CONTEXT_YIELDED;
  if (replace_during_entry && id==0 && entries[id]==1)
    slots[id].execution.instance=++starts;
  return true;
}
bool el0_context_diag_get_info(unsigned int id,el0_context_diag_info_t *info) {
  *info=slots[id];return true;
}
bool el0_context_get_info(unsigned int id,el0_context_info_t *info) {
  *info=slots[id].execution;return true;
}
bool el0_context_get_frame(unsigned int id,exception_frame_t *frame) {
  *frame=frames[id];return true;
}
bool el0_context_get_fault(process_ref_t reference,el0_context_fault_t *fault)
    {
  unsigned int id = reference.slot;
  *fault=(el0_context_fault_t){0};return slots[id].execution.state==EL0_CONTEXT_FAULTED;
}
process_result_t el0_context_destroy(process_ref_t reference) {
  unsigned int id = reference.slot;
  if (!el0_context_associated(reference) ||
      slots[id].execution.lifetime!=EL0_INSTANCE_TERMINATED ||
      slots[id].execution.reclamation!=INSTANCE_RECLAIM_COMPLETE)
    return PROCESS_REJECTED;
  slots[id].execution=(el0_context_info_t){0};resets++;return PROCESS_OK;
}
static void fresh(void) {
  memset(slots,0,sizeof(slots));used=starts=resets=0;output[0]=0;
  idle=true;corrupt=false;replace_during_entry=false;
}
int main(void) {
  fresh();idle=false;development_contexts(0);assert(!starts && !resets);
  fresh();slots[0].execution.state=EL0_CONTEXT_READY;
  development_contexts(0);assert(!starts && !resets);
  for (unsigned int v=0;v<=EL0_CONTEXT_DIAG_ALIAS;v++) {
    fresh();development_contexts(v);
    assert(starts==(v ? 4U : 2U) && resets==starts);
    assert(!strstr(output,"FAIL") && strstr(output,"isolation/cleanup: PASS"));
    assert(el0_diag_contexts_empty());
  }
  fresh();corrupt=true;development_contexts(EL0_CONTEXT_DIAG_FAULT);
  assert(strstr(output,"isolation/cleanup: FAIL") && resets==2);
  fresh();replace_during_entry=true;development_contexts(EL0_CONTEXT_DIAG_NORMAL);
  assert(strstr(output,"isolation/cleanup: FAIL") && resets==1);
  assert(slots[0].execution.instance && slots[0].execution.state!=EL0_CONTEXT_EMPTY);
  puts("Development contexts: admission/two-entry faults/both owners/peer corruption/cleanup PASS");
}

bool el0_context_instance_live(unsigned int id, uint64_t instance) {
  return el0_context_associated((process_ref_t){id, instance});
}

bool el0_context_terminate(process_ref_t reference) {
  if (!el0_context_associated(reference)) return false;
  slots[reference.slot].execution.lifetime=EL0_INSTANCE_TERMINATED;
  slots[reference.slot].execution.reclamation=INSTANCE_RECLAIM_COMPLETE;
  return true;
}
void el0_context_reclaim_step(void) { }

const application_t *application_catalogue_lookup(application_selector_t selector) {
  static const application_t application={.selector=APPLICATION_DIAGNOSTIC};
  return selector==APPLICATION_DIAGNOSTIC ? &application : NULL;
}
