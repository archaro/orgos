// Native model of architecture transitions; the serial coordinator, borrow
// lifetime, probes, trap whitelist and IRQ capture are production C.
#include <assert.h>
#include <stdio.h>
#include "../src/development/el0_test.c"
#include "kernel_status.h"
extern void exception_irq_entry(exception_frame_t *,vaddr_t);
static user_space_borrow_t entered_lease;
static kernel_irq_record_t captured[2];
static uint64_t model_code=EL0_TEST_CODE_CANARY;
const void *native_serial_code(paddr_t pa,size_t bytes) {
  return pa==(uintptr_t)&el0_test_code_canary && bytes==8 ? &model_code : NULL;
}
void el0_test_prepare_stack(void *alias,vaddr_t va) {
  assert(va==EL0_STACK_VA && alias==serial_space.space->stack.alias);
  *(uint32_t *)alias=0xd4200000; // Known instruction, only tested through UXN.
}
static void patterns(exception_frame_t *f) {
  for (unsigned int n=0;n<31;n++)
    f->x[n]=n ? 0x9abc567812340100ULL+n : EL0_TEST_RESULT;
}
static void svc(exception_frame_t *f,unsigned int immediate,const char *resume) {
  patterns(f);f->esr=(0x15ULL<<26)|(1ULL<<25)|immediate;
  f->elr=(uintptr_t)resume;
  exception_frame_t bad=*f;bad.elr+=4;
  assert(!el0_test_handle_exception(&bad));
  assert(el0_test_handle_exception(f));
}
uint64_t el0_test_enter(void) {
  exception_frame_t continuation={.spsr=5,.elr=0x410300,.sp=0x183fd0};
  entered_lease=serial_space;
  el0_test_begin(&continuation);
  assert(!user_space_return(entered_lease) &&
      user_space_destroy(entered_lease.owner)==USER_SPACE_REJECTED);
  kernel_irq_arm();
  exception_frame_t irq={.vector=9,.spsr=0,.elr=serial_space.space->diagnostic.range.start,
      .sp=EL0_STACK_TOP,.sp_el0=EL0_STACK_TOP};
  exception_irq_entry(&irq,0x410008);
  assert(kernel_irq_read(captured) && captured[1].verified && captured[1].complete &&
      captured[1].execution.owner==EXECUTION_OWNER_SERIAL &&
      !captured[1].execution.process.instance && !captured[1].execution.image_available);
  exception_frame_t frame={.vector=8,.spsr=0xa0000000,.sp=EL0_STACK_TOP-16,.sp_el0=EL0_STACK_TOP-16};
  svc(&frame,EL0_TEST_CHECK_SVC,el0_test_check_resume);
  patterns(&frame);frame.esr=1ULL<<25;frame.elr=(uintptr_t)el0_test_privileged;
  assert(el0_test_handle_exception(&frame));
  svc(&frame,EL0_TEST_MEMORY_BEGIN_SVC,el0_test_memory_begin_resume);
  patterns(&frame);frame.x[10]=backing((const void *)&el0_test_kernel_canary);
  frame.far=frame.x[10];frame.elr=(uintptr_t)el0_test_kernel_read;
  frame.esr=0x92000000|kernel_user_alias_fault(serial_space.space,frame.far);
  exception_frame_t bad=frame;bad.far++;
  assert(!el0_test_handle_exception(&bad) && el0_test_handle_exception(&frame));
  svc(&frame,EL0_TEST_READ_DONE_SVC,el0_test_read_done_resume);
  patterns(&frame);frame.x[10]=(uintptr_t)&el0_test_code_canary;
  frame.far=frame.x[10];frame.elr=(uintptr_t)el0_test_code_write;frame.esr=0x9200004f;
  bad=frame;bad.esr^=1;assert(!el0_test_handle_exception(&bad));
  assert(el0_test_handle_exception(&frame));
  svc(&frame,EL0_TEST_WRITE_DONE_SVC,el0_test_write_done_resume);
  patterns(&frame);frame.x[10]=EL0_STACK_VA;frame.x[12]=(uintptr_t)el0_test_exec_resume;
  frame.far=EL0_STACK_VA;frame.elr=EL0_STACK_VA;frame.esr=0x8200000f;
  bad=frame;bad.x[12]+=4;assert(!el0_test_handle_exception(&bad));
  assert(el0_test_handle_exception(&frame));
  svc(&frame,EL0_TEST_EXIT_SVC,el0_test_exit_resume);
  assert(!memcmp(&frame,&continuation,sizeof(frame)) && !el0_test_active());
  return 0; // Native C does not establish actual AArch64 register preservation.
}
void native_serial_evidence_test(void) {
  page_stats_t before,after;assert(page_get_stats(&before));
  for (unsigned int round=0;round<4;round++) {
    el0_test_result_t result;
    assert(el0_test_run(&result));
    assert(page_get_stats(&after) && !memcmp(&before,&after,sizeof(before)));
    assert(!mmu_activate_borrowed_space(entered_lease));
    user_space_ref_t owner;
    assert(user_space_create(development_application(),USER_SPACE_DIAGNOSTIC,&owner)==USER_SPACE_OK);
    user_space_borrow_t reused;assert(user_space_borrow(owner,&reused));
    assert(reused.space->space->root_physical==captured[1].execution.root &&
        !mmu_activate_borrowed_space(entered_lease));
    extern bool native_forbid_live_audit;
    native_forbid_live_audit=true;
    static kernel_irq_record_t later[2];
    assert(kernel_irq_read(later) && !memcmp(captured,later,sizeof(captured)));
    native_forbid_live_audit=false;
    assert(mmu_activate_borrowed_space(reused));
    paddr_t selected=mmu_current_root();
    el0_test_result_t rejected;
    assert(!el0_test_run(&rejected) && mmu_current_root()==selected &&
        user_space_lease_valid(reused));
    assert(mmu_restore_kernel_space());
    assert(user_space_return(reused) && user_space_destroy(owner)==USER_SPACE_OK);
  }
  assert(page_get_stats(&after) && !memcmp(&before,&after,sizeof(before)));
  puts("Serial diagnostic: actual borrowed coordinator/probes/trap whitelist/cleanup and historical PA reuse PASS");
}
void native_serial_failure_expected(void) {
  page_stats_t before,after;assert(page_get_stats(&before));
  el0_test_result_t result;
  assert(!el0_test_run(&result) && !el0_test_active());
  assert(page_get_stats(&after) && !memcmp(&before,&after,sizeof(before)));
  assert(mmu_current_root()==mmu_kernel_address_space()->root_physical);
}
