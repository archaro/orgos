#include "process_reference_test.h"
// Actual exception observation and context evidence paths; architecture only
// is modeled. No production test setter or alternate evidence validator.
static const mmu_address_space_t modeled_upper={.root_physical=0x220000};
const mmu_address_space_t *mmu_high_address_space(void) {return &modeled_upper;}
void kernel_observe(kernel_observation_t *o) {
  *o=(kernel_observation_t){0x410100,0x183ff0};
}
uint64_t kernel_read_vbar(void) {return 0x410000;}
uint64_t irq_count(void) {return modeled_irqs;}
uint32_t irq_dispatch_observed(const exception_frame_t *f) {
  if (modeled_irq_source!=1023) modeled_irqs++;
  if (modeled_irq_source==GIC_IRQ_EXECUTION_TIMER) execution_watchdog_irq(f);
  return modeled_irq_source;
}
bool kernel_physical_address(uint64_t va,uint64_t n,paddr_t *pa) {
  if (!n) return false;
  *pa=va&0xffffff;return true;
}
bool mmu_translate(uint64_t va,mmu_translation_t *t) {
  *t=(mmu_translation_t){.virtual_address=va,.physical_address=va&0xffffff};
  return true;
}
bool mmu_translate_write(uint64_t va,mmu_translation_t *t) {
  return mmu_translate(va,t);
}
bool __real_mmu_space_inspect(const mmu_address_space_t *,vaddr_t,
    mmu_descriptor_info_t *);
bool __wrap_mmu_space_inspect(const mmu_address_space_t *s,vaddr_t va,
    mmu_descriptor_info_t *i) {
  assert(!forbid_inspection);inspections++;
  if (inspection_failure) return false;
  if (s==&modeled_upper) {
    bool code=va>=0x400000;
    uint64_t leaf;
    assert(mmu_leaf_descriptor(va&0xfffff000,MMU_DESC_PAGE,
        (mmu_mapping_attrs_t){.ap=code?2:0,.attr_index=MMU_ATTR_NORMAL_WB,
          .shareability=3,.access_flag=true,.pxn=!code,.uxn=true},&leaf));
    *i=(mmu_descriptor_info_t){.virtual_address=va,
        .physical_address=va&0xffffff,.leaf_descriptor=leaf,
        .access_permissions=code?2:0,.attr_index=MMU_ATTR_NORMAL_WB,
        .access_flag=true,.pxn=!code,.uxn=true,.kind=MMU_DESC_PAGE};
    return true;
  }
  return __real_mmu_space_inspect(s,va,i);
}
static kernel_irq_record_t historical[2], readback[2];
static void execution_evidence_tests(void) {
  assert(native_retire(test_reference(0)));
  assert(native_retire(test_reference(1)));
  kernel_irq_clear();
  assert(kernel_irq_read(readback) && !readback[0].observed &&
      !readback[1].observed);
  exception_frame_t el1={.vector=5,.spsr=5,.elr=0x410200,.sp=0x183fe0};
  uint64_t before=inspections;
  modeled_irq_source=GIC_IRQ_UART0;
  exception_irq_entry(&el1,0x410004);
  assert(inspections==before); // Unarmed path never inspects mappings.
  assert((el0_context_create_application(0,test_application(),NULL) == PROCESS_OK));
  observe_irqs=true;expect_unarmed_irq=true;trap=CALL;
  assert(el0_context_resume(test_reference(0)));
  expect_unarmed_irq=false;observe_irqs=false;
  assert(native_retire(test_reference(0)));
  kernel_irq_arm();
  modeled_irq_source=1023;
  exception_irq_entry(&el1,0x410004);
  assert(kernel_irq_read(readback) && readback[0].observed &&
      !readback[0].complete && !readback[0].verified &&
      readback[0].source==1023); // Incomplete/spurious differs from absent.
  uint64_t spurious_token=readback[0].sequence;
  modeled_irq_source=GIC_IRQ_UART0;
  exception_irq_entry(&el1,0x410004);
  assert(kernel_irq_read(readback) && readback[0].complete &&
      readback[0].verified && readback[0].sequence>spurious_token &&
      readback[0].execution.owner==EXECUTION_OWNER_KERNEL &&
      !readback[0].execution.process.instance);
  assert((el0_context_create_application(0,test_application(),NULL) == PROCESS_OK));
  process_ref_t original=test_reference(0);
  observe_irqs=true;trap=FAULT;
  assert(el0_context_resume(original));
  el0_context_fault_t fault;
  assert(el0_context_get_fault(original,&fault));
  assert(fault.evidence.process.instance==original.instance &&
      fault.evidence.process.slot==original.slot && fault.evidence.entry==1 &&
      fault.evidence.image_available && fault.evidence.finalized &&
      fault.evidence.continuation_valid && fault.evidence.instruction.valid);
  assert(kernel_irq_read(historical) && historical[1].verified);
  execution_evidence_t *e=&historical[1].execution;
  assert(e->owner==EXECUTION_OWNER_PROCESS &&
      e->process.instance==original.instance && e->entry==1 &&
      e->machine.ttbr0==e->root && e->instruction.inspected &&
      e->instruction.expected && e->instruction.valid &&
      e->instruction.actual.physical_address==e->instruction.expected_pa &&
      e->stack_pa==info(0).physical_stack && e->stack_valid);
  // Poison all borrowed source objects. A retained read must neither fetch
  // the original description nor walk any original root/backing/metadata.
  user_space_t *description=(user_space_t *)el0_context_slot_space(0);
  user_space_t saved_description=*description;
  description->image=(const application_image_t *)1;
  description->space=(const mmu_address_space_t *)1;
  description->stack.alias=(unsigned char *)1;
  forbid_inspection=true;native_forbid_live_audit=true;
  assert(kernel_irq_read(readback));
  assert(!memcmp(historical,readback,sizeof(historical)));
  el0_context_fault_t retained;
  assert(el0_context_get_fault(original,&retained));
  assert(!memcmp(&fault,&retained,sizeof(fault)));
  assert(kernel_irq_read(readback));
  assert(!memcmp(historical,readback,sizeof(historical)));
  forbid_inspection=false;native_forbid_live_audit=false;
  *description=saved_description;
  assert(native_retire(original));
  assert((el0_context_create_application(0,test_application(),NULL) == PROCESS_OK));
  assert(!el0_context_get_fault(original,&retained));
  // Root/backing addresses are reused by a fresh exact instance. Historical
  // image/geometry remain values even if the current association changes.
  saved_description=*description;
  application_image_t replacement=*description->image;
  replacement.identity.bytes[0]^=0xff;
  replacement.stack.start+=16;
  description->image=&replacement;
  description->stack.physical=(kernel_range_t){0xdead000,0xdeae000};
  forbid_inspection=true;native_forbid_live_audit=true;
  assert(kernel_irq_read(readback));
  assert(!memcmp(historical,readback,sizeof(historical)));
  forbid_inspection=false;native_forbid_live_audit=false;*description=saved_description;
  assert(native_retire(test_reference(0)));
  assert((el0_context_create_application(0,test_application(),NULL) == PROCESS_OK));
  kernel_irq_arm();trap=WATCHDOG;
  assert(el0_context_resume(test_reference(0)));
  el0_context_timeout_t timeout;
  assert(el0_context_get_timeout(test_reference(0),&timeout));
  assert(kernel_irq_read(historical) && historical[1].verified &&
      historical[1].redirected);
  e=&historical[1].execution;
  assert(e->process.instance==timeout.evidence.process.instance &&
      e->entry==timeout.execution.entry && e->machine.ttbr0==e->root &&
      e->returned_machine.ttbr0!=e->root &&
      !memcmp(&historical[1].frame,&timeout.interrupted,sizeof(el1)) &&
      !memcmp(&historical[1].execution.continuation,&timeout.evidence.continuation,
          sizeof(el1)) && timeout.interrupted.esr==0xbaad);
  description->image=(const application_image_t *)1;
  description->space=(const mmu_address_space_t *)1;
  forbid_inspection=true;native_forbid_live_audit=true;
  el0_context_timeout_t retained_timeout;
  assert(el0_context_get_timeout(test_reference(0),&retained_timeout));
  assert(!memcmp(&timeout,&retained_timeout,sizeof(timeout)));
  assert(kernel_irq_read(readback));
  assert(!memcmp(historical,readback,sizeof(historical)));
  forbid_inspection=false;native_forbid_live_audit=false;*description=saved_description;
  observe_irqs=false;
  assert(native_retire(test_reference(0)));
  assert((el0_context_create_application(0,test_application(),NULL) == PROCESS_OK));
  trap=FAULT;invalid_user_frame=true;
  assert(el0_context_resume(test_reference(0)));
  invalid_user_frame=false;
  assert(el0_context_get_fault(test_reference(0),&fault));
  assert(fault.frame.elr==1 && fault.frame.sp==3 &&
      fault.evidence.captured && !fault.evidence.instruction.valid &&
      !fault.evidence.instruction.expected && !fault.evidence.stack_valid &&
      fault.evidence.finalized && fault.evidence.continuation_valid);
  assert(native_retire(test_reference(0)));
  const uint64_t bad_pc[]={test_application()->image.entry+1,
      test_application()->image.stack.start,0x810000000ULL,test_application()->image.entry};
  for (unsigned int n=0;n<4;n++) {
    assert((el0_context_create_application(0,test_application(),NULL) == PROCESS_OK));
    observe_irqs=true;kernel_irq_arm();
    invalid_user_frame=true;invalid_pc=bad_pc[n];
    invalid_sp=n==3 ? test_application()->image.stack.end+16 : test_application()->image.stack.end;
    assert(el0_context_resume(test_reference(0)));
    invalid_user_frame=false;
    assert(el0_context_get_fault(test_reference(0),&fault));
    assert(fault.evidence.instruction.inspected && fault.evidence.finalized);
    assert(kernel_irq_read(readback) && readback[1].observed &&
        readback[1].complete && !readback[1].verified);
    if (n==0) assert(fault.evidence.instruction.expected &&
        !fault.evidence.instruction.valid && fault.evidence.stack_valid);
    if (n==1) assert(!fault.evidence.instruction.expected &&
        fault.evidence.instruction.actual.kind==MMU_DESC_PAGE &&
        fault.evidence.instruction.actual.uxn);
    if (n==2) assert(!fault.evidence.instruction.expected &&
        fault.evidence.instruction.actual.kind==MMU_DESC_UNMAPPED);
    if (n==3) assert(fault.evidence.instruction.valid &&
        !fault.evidence.stack_valid && fault.evidence.stack_mapping_valid);
    assert(native_retire(test_reference(0)));
  }
  observe_irqs=false;
  assert((el0_context_create_application(0,test_application(),NULL) == PROCESS_OK));
  fail_capture_inspection=true;
  assert(el0_context_resume(test_reference(0)));
  fail_capture_inspection=false;
  assert(el0_context_get_fault(test_reference(0),&fault));
  assert(fault.evidence.instruction.expected &&
      !fault.evidence.instruction.inspected &&
      !fault.evidence.instruction.valid && !fault.evidence.stack_inspected &&
      !fault.evidence.instruction.actual.physical_address &&
      !fault.evidence.instruction.actual.leaf_descriptor &&
      fault.evidence.finalized && fault.evidence.continuation_valid);
  assert(native_retire(test_reference(0)));
  modeled_irq_source=GIC_IRQ_UART0;
  extern void native_serial_evidence_test(void);
  native_serial_evidence_test();
  kernel_irq_clear();
  puts("Execution evidence: actual IRQ/fault/timeout paths, owner/entry, reuse and poison PASS");
}
