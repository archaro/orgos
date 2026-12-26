// Native-only scope access permits ending the modeled serial entry without
// emulating its assembly workload. Attribution/capture are production code.
#include <assert.h>
#include "../src/development/el0_test.c"
#include "kernel_status.h"
extern void exception_irq_entry(exception_frame_t *, vaddr_t);
void native_serial_evidence_test(void) {
  const user_space_t *space=mmu_context_user_space(0);
  assert(mmu_activate_address_space(space->space));
  exception_frame_t kernel={.spsr=5,.elr=0x410300,.sp=0x183fd0};
  el0_test_begin(&kernel);
  kernel_irq_arm();
  exception_frame_t original={.vector=9,.spsr=0,
      .elr=space->diagnostic.range.start,
      .sp=space->image->stack.end,.sp_el0=space->image->stack.end};
  exception_irq_entry(&original,0x410008);
  assert(mmu_restore_kernel_space());
  static kernel_irq_record_t r[2];
  assert(kernel_irq_read(r) && r[1].verified && r[1].complete &&
      r[1].execution.owner==EXECUTION_OWNER_SERIAL &&
      !r[1].execution.process.instance && !r[1].execution.image_available &&
      r[1].execution.entry==entries &&
      r[1].execution.diagnostic.range.start==space->diagnostic.range.start &&
      r[1].execution.diagnostic.physical==space->diagnostic.physical);
  stage=TEST_IDLE;kernel_context=NULL;
}
