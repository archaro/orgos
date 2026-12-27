#include "process_reference_test.h"
#include "user_space_factory.h"
#include "kernel_roots.h"
#include "page.h"
#include "kernel_map.h"
// Actual allocator/construction/registry calls are interposed only to stop
// at named failure boundaries. Successful calls always execute production C.
static unsigned int acquire_calls, free_calls, construction_calls;
static unsigned int fail_acquire, fail_construct;
static bool fail_build, fail_validation, fail_registration;
static unsigned int mutate_build, candidate_validations, fail_validation_at;
static unsigned int fail_release;
static bool unexpected_selection;
static paddr_t acquired_pa[7], freed_pa[7];
static unsigned int acquired_count[7], freed_count[7];
extern bool __real_page_alloc(paddr_t *);
extern bool __real_page_alloc_run(unsigned int,unsigned int,paddr_t *);
extern bool __real_page_free_run(paddr_t,unsigned int);
bool __wrap_page_alloc(paddr_t *pa) {
  unsigned int n=++acquire_calls;
  if (n==fail_acquire) return false;
  bool ok=__real_page_alloc(pa);
  if(ok && n<=7){acquired_pa[n-1]=*pa;acquired_count[n-1]=1;}
  return ok;
}
bool __wrap_page_alloc_run(unsigned int n,unsigned int align,paddr_t *pa) {
  unsigned int call=++acquire_calls;
  if(call==fail_acquire)return false;
  bool ok=__real_page_alloc_run(n,align,pa);
  if(ok && call<=7){acquired_pa[call-1]=*pa;acquired_count[call-1]=n;}
  return ok;
}
bool __wrap_page_free_run(paddr_t pa,unsigned int n) {
  if(free_calls<7){freed_pa[free_calls]=pa;freed_count[free_calls]=n;}
  free_calls++;if(free_calls==fail_release)return false;
  return __real_page_free_run(pa,n);
}
#define WRAP(name,args,call) \
extern bool __real_##name args; \
bool __wrap_##name args { \
  if(++construction_calls==fail_construct)return false; \
  return __real_##name call; \
}
WRAP(mmu_space_init,(mmu_address_space_t *s,mmu_geometry_t g,
    const mmu_table_ref_t *r,size_t n,paddr_t pa),(s,g,r,n,pa))
WRAP(mmu_space_link_table,(mmu_address_space_t *s,vaddr_t va,unsigned int level,
    paddr_t pa),(s,va,level,pa))
WRAP(mmu_space_map,(mmu_address_space_t *s,vaddr_t va,paddr_t pa,uint64_t size,
    mmu_descriptor_kind_t k,mmu_mapping_attrs_t a),(s,va,pa,size,k,a))
WRAP(mmu_space_seal,(mmu_address_space_t *s),(s))
#undef WRAP
extern bool __real_kernel_user_build(const user_space_t *);
extern bool __real_kernel_user_valid(const user_space_t *);
extern bool __real_kernel_roots_register_user(const user_space_t *,uint64_t);
bool __wrap_kernel_user_build(const user_space_t *d) {
  if (!d) return __real_kernel_user_build(d);
  user_space_t *bad=(user_space_t *)d;
  mmu_table_ref_t *refs=(mmu_table_ref_t *)d->tables;
  switch(mutate_build) {
    case 1:bad->writable.physical=user_space_boot_layout()->stack;break;
    case 2:bad->stack.physical=user_space_boot_layout()->bss;break;
    case 3:refs[4]=refs[1];break;
    case 4:refs[1].level=3;break;
    case 5:bad->writable.alias++;break;
    case 6:refs[2].entries++;break;
    case 7:refs[1]=refs[2];break;
    case 8:bad->writable.physical.end+=4096;break;
    case 9:bad->diagnostic.executable=!bad->diagnostic.executable;break;
    case 10:bad->image=NULL;break;
    case 11:bad->image=&application_catalogue_lookup(APPLICATION_CONSOLE)->image;break;
  }
  return !fail_build && __real_kernel_user_build(d);
}
bool __wrap_kernel_user_valid(const user_space_t *d) {
  if(d) {
    candidate_validations++;
    if(fail_validation || candidate_validations==fail_validation_at)return false;
  }
  return __real_kernel_user_valid(d);
}
bool __wrap_kernel_roots_register_user(const user_space_t *d,uint64_t generation) {
  if(unexpected_selection) {kernel_root_write(d->space->root_physical);return false;}
  return !fail_registration && __real_kernel_roots_register_user(d,generation);
}
extern void native_factory_registry_init(void);
extern uint64_t native_invalidations;
extern uint64_t native_process_sequence(void);
extern void native_alias_failure(unsigned int);
static page_stats_t factory_stats(void) {
  page_stats_t s;assert(page_get_stats(&s));return s;
}
static void factory_injection_clear(void) {
  acquire_calls=free_calls=construction_calls=0;
  fail_acquire=fail_construct=mutate_build=0;
  candidate_validations=fail_validation_at=fail_release=0;
  fail_build=fail_validation=fail_registration=unexpected_selection=false;
  native_alias_failure(0);
}
static void failed_factory(page_stats_t baseline) {
  uint64_t sequence=native_process_sequence();
  kernel_roots_t before;memcpy(&before,kernel_roots_current(),sizeof(before));
  uint64_t invalidations=native_invalidations;
  user_space_ref_t out={9,99};
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&out)==(fail_acquire ?
      USER_SPACE_UNAVAILABLE : USER_SPACE_FAILED));
  assert(out.slot==9 && out.generation==99);
  assert(native_process_sequence()==sequence);
  page_stats_t after=factory_stats();
  assert(!memcmp(&baseline,&after,sizeof(after)));
  unsigned int successful=fail_acquire ? fail_acquire-1 : 7;
  assert(free_calls==successful);
  for(unsigned int n=0;n<successful;n++)
    assert(freed_pa[n]==acquired_pa[successful-1-n] &&
        freed_count[n]==acquired_count[successful-1-n]);
  assert(kernel_roots_current()->count==1 && mmu_kernel_valid());
  assert(!memcmp(&before,kernel_roots_current(),sizeof(before)));
  assert(invalidations==native_invalidations);assert(mmu_kernel_valid());
}
static void factory_initial_bytes(const user_space_t *s) {
  const application_image_t *i=s->image;
  uint64_t offset=i->data_start-i->writable.start;
  for(unsigned int n=0;n<EL0_APP_DATA_BYTES;n++) {
    unsigned char expected=n>=offset && n-offset<i->data_size ?
        i->data_template[n-offset] : 0;
    assert(s->writable.alias[n]==expected);
  }
  for(unsigned int n=0;n<EL0_STACK_BYTES;n++)assert(!s->stack.alias[n]);
}
#include "generalized_process_test.inc"

void runtime_factory_tests(void) {
  assert(el0_context_empty(0) && el0_context_empty(1));
  physmem_map_t map={.bank_count=1,.reservation_count=1,
    .banks={{0,0x350000}},.reservations={{0,0x310000,PHYSMEM_RESERVED_KERNEL}}};
  assert(page_init(&map));
  page_stats_t baseline=factory_stats();
  assert(baseline.free_pages==64 && !page_allocation_valid(0x310000,1));
  factory_injection_clear();assert(mmu_kernel_valid());
  generalized_process_tests();
  extern void mixed_image_tests(void);
  mixed_image_tests();
  fixed_process_script=true;application_status=0;
  extern void development_processes(void);
  development_processes();
  fixed_process_script=false;application_status=-7;
  assert(process_rounds==8 && process_passes==1);
  puts("Fixed process procedure: actual creation/alternating execution/fault/destruction/8 reuse rounds PASS");
  extern void native_serial_failure_expected(void);
  for (unsigned int n=1;n<=2*USER_SPACE_ALLOCATIONS;n++) {
    factory_injection_clear();fail_acquire=n;native_serial_failure_expected();
  }
  factory_injection_clear();fail_registration=true;native_serial_failure_expected();
  factory_injection_clear();
  puts("Serial diagnostic: recoverable first/second space allocation and registration failures restore accounting PASS");
  user_space_ref_t a;
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK);
  unsigned int stages=construction_calls;
  assert(stages>8 && user_space_destroy(a)==USER_SPACE_OK);
  for(unsigned int n=1;n<=7;n++) {
    factory_injection_clear();fail_acquire=n;failed_factory(baseline);
  }
  for(unsigned int n=1;n<=stages;n++) {
    factory_injection_clear();fail_construct=n;failed_factory(baseline);
  }
  for(unsigned int n=1;n<=7;n++) {
    factory_injection_clear();native_alias_failure(n);failed_factory(baseline);
  }
  for(unsigned int mode=1;mode<=11;mode++) {
    factory_injection_clear();mutate_build=mode;failed_factory(baseline);
  }
  factory_injection_clear();fail_build=true;failed_factory(baseline);
  for(unsigned int n=1;n<=2;n++) {
    factory_injection_clear();fail_validation_at=n;failed_factory(baseline);
  }
  factory_injection_clear();fail_registration=true;failed_factory(baseline);
  factory_injection_clear();
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK);
  user_space_borrow_t first;
  assert(user_space_borrow(a,&first));
  kernel_roots_t one_before=*kernel_roots_current();
  assert(!kernel_roots_register_user(first.space,a.generation));
  assert(!memcmp(&one_before,kernel_roots_current(),sizeof(one_before)));
  assert(user_space_return(first));
  user_space_ref_t b;assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&b)==USER_SPACE_OK);
  user_space_borrow_t x,y;
  assert(user_space_borrow(a,&x) && user_space_borrow(b,&y));
  assert(!el0_context_associated((process_ref_t){a.slot,a.generation}) &&
      !application_authority_grant(APPLICATION_GRANT_USB_POLICY,(process_ref_t){a.slot,a.generation}));
  kernel_roots_t *registry=kernel_roots_current();
  paddr_t saved_root=registry->spaces[2]->root_physical;
  registry->spaces[2]->root_physical=registry->spaces[1]->root_physical;
  assert(!kernel_roots_valid(registry));
  registry->spaces[2]->root_physical=saved_root;
  uint64_t saved_generation=registry->generations[1];
  registry->generations[1]=0;
  assert(!kernel_roots_valid(registry) && !kernel_roots_users_valid(registry,false));
  registry->generations[1]=saved_generation;
  assert(!user_space_registration_valid(x.space,0));
  assert(kernel_user_valid(x.space) && kernel_user_valid(y.space));
  user_space_ref_t untouched={9,99};page_stats_t full=factory_stats();
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&untouched)==USER_SPACE_UNAVAILABLE &&
      untouched.slot==9 && untouched.generation==99);
  page_stats_t same=factory_stats();assert(!memcmp(&full,&same,sizeof(full)));
  // A registration names canonical owned metadata; duplicate/copy requests
  // cannot publish a second root or borrowed stack-local description.
  kernel_roots_t roots_before=*kernel_roots_current();
  assert(!kernel_roots_register_user(x.space,a.generation));
  assert(!kernel_roots_register_user((const user_space_t *)1,a.generation));
  user_space_t copy=*x.space;
  assert(!kernel_roots_register_user(&copy,a.generation));
  assert(!memcmp(&roots_before,kernel_roots_current(),sizeof(roots_before)));
  user_space_borrow_t invalid=x;invalid.owner.slot=1-a.slot;
  assert(!mmu_activate_borrowed_space(invalid));
  invalid=x;invalid.space=(const user_space_t *)1;
  assert(!mmu_activate_borrowed_space(invalid));
  // Self-consistent private mapping substitutions still lack ledger ownership.
  copy=*x.space;copy.stack=y.space->stack;
  uint64_t *leaf=x.space->tables[4].entries;
  uint64_t original_leaf=leaf[0];
  leaf[0]=(original_leaf&~0x0000000ffffff000ULL)|copy.stack.physical.start;
  assert(!user_space_owned(&copy) && !kernel_user_valid(&copy));
  leaf[0]=original_leaf;
  copy=*x.space;copy.writable.alias=y.space->writable.alias;
  copy.writable.physical=y.space->writable.physical;
  assert(!user_space_owned(&copy) && !kernel_user_valid(&copy));
  mmu_table_ref_t *refs=(mmu_table_ref_t *)x.space->tables;
  mmu_table_ref_t saved_ref=refs[1];refs[1]=y.space->tables[1];
  assert(!kernel_roots_users_valid(kernel_roots_current(),false));
  refs[1]=saved_ref;
  assert(kernel_roots_users_valid(kernel_roots_current(),false));
  // Independently validate every descriptor, including unused holes.
  for(unsigned int t=0;t<5;t++)for(unsigned int n=0;n<512;n++) {
    uint64_t *word=&x.space->tables[t].entries[n], original=*word;
    *word^=1;assert(!kernel_user_valid(x.space));*word=original;
  }
  assert(!page_allocation_valid(x.space->stack.physical.start+1,1));
  assert(!page_allocation_valid(x.space->stack.physical.start,0));
  assert(!page_allocation_valid(0x34f000,2));
  assert(page_allocation_valid(x.space->writable.physical.start,4));
  const application_image_t *image=x.space->image;
  for(unsigned int n=0;n<EL0_APP_DATA_BYTES;n++) {
    unsigned int offset=image->data_start-image->writable.start;
    unsigned char expected=n>=offset && n-offset<image->data_size ?
        image->data_template[n-offset] : 0;
    assert(x.space->writable.alias[n]==expected);
  }
  for(unsigned int n=0;n<EL0_STACK_BYTES;n++)assert(!x.space->stack.alias[n]);
  assert(x.space->stack.physical.start!=y.space->stack.physical.start);
  assert(mmu_activate_borrowed_space(x));
  assert(user_space_mapping_probe(x,y));
  assert(user_space_destroy(a)==USER_SPACE_REJECTED && !user_space_return(x));
  user_space_borrow_t no_token=x;no_token.token=0;
  assert(!mmu_activate_borrowed_space(no_token));
  assert(mmu_restore_kernel_space());
  assert(user_space_return(x) && user_space_return(y));
  assert(!mmu_activate_borrowed_space(x) && !user_space_return(x));
  user_space_borrow_t repeated;
  assert(user_space_borrow(a,&repeated));
  assert(!user_space_return(x) && !mmu_activate_borrowed_space(x));
  assert(user_space_return(repeated));
  const user_space_t *attached=x.space;
  // Real process admission, exception and synchronous service claim path.
  assert(user_space_borrow(a,&repeated));
  assert(el0_context_create_application(0,test_application(),NULL)==PROCESS_UNAVAILABLE);
  assert(user_space_destroy(b)==USER_SPACE_OK);
  assert((el0_context_create_application(0,test_application(),NULL) == PROCESS_OK));trap=CALL;
  assert(info(0).address_space_root!=attached->space->root_physical);
  assert(el0_context_resume(test_reference(0)));
  el0_syscall_request_t request;
  assert(el0_context_syscall_begin(0,&request));
  assert(!mmu_activate_borrowed_space(repeated) && !user_space_return(repeated));
  assert(el0_context_syscall_complete(0,0,0));
  assert(user_space_return(repeated));
  assert(el0_context_resume(test_reference(0)));
  assert(el0_context_syscall_begin(0,&request));
  assert(user_space_destroy(a)==USER_SPACE_REJECTED);
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&untouched)==USER_SPACE_REJECTED);
  assert(el0_context_syscall_complete(0,0,0));
  assert(el0_context_terminate(test_reference(0)));
  assert(native_retire(test_reference(0)));
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&b)==USER_SPACE_OK);
  // Corrupt ownership/mapping preflight never unregisters or frees backing.
  uint64_t invalid_before=native_invalidations;
  uint64_t original=attached->tables[4].entries[0];
  attached->tables[4].entries[0]^=1;
  assert(user_space_destroy(a)==USER_SPACE_CORRUPT);
  assert(native_invalidations==invalid_before && kernel_roots_current()->count==3);
  attached->tables[4].entries[0]=original;
  // Retain an actual EL1 IRQ observation with this factory root selected.
  assert(user_space_borrow(a,&x));kernel_irq_arm();
  assert(mmu_activate_borrowed_space(x));
  exception_frame_t irq={.vector=5,.spsr=5,.elr=0x410200,.sp=0x183fe0};
  modeled_irq_source=GIC_IRQ_UART0;exception_irq_entry(&irq,0x410004);
  static kernel_irq_record_t old[2],later[2];
  assert(kernel_irq_read(old) && old[0].observed &&
      old[0].execution.machine.ttbr0==x.space->space->root_physical);
  assert(mmu_restore_kernel_space() && user_space_return(x));
  user_space_ref_t stale=a;
  paddr_t old_root=x.space->space->root_physical;
  paddr_t old_data=x.space->writable.physical.start;
  for(unsigned int n=0;n<16;n++) {
    assert(user_space_borrow(a,&repeated));
    memset(repeated.space->writable.alias,0xa5,EL0_APP_DATA_BYTES);
    memset(repeated.space->stack.alias,0x5a,EL0_STACK_BYTES);
    assert(user_space_return(repeated));
    uint64_t tlb=native_invalidations;
    assert(user_space_destroy(a)==USER_SPACE_OK);
    assert(native_invalidations==tlb+1);
    assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK && a.generation!=stale.generation);
    assert(user_space_borrow(a,&repeated));
    factory_initial_bytes(repeated.space);
    assert(repeated.space->space->root_physical==old_root &&
        repeated.space->writable.physical.start==old_data);
    assert(!mmu_activate_borrowed_space(x) &&
        !user_space_lease_valid(x) &&
        user_space_destroy(stale)==USER_SPACE_REJECTED);
    forbid_inspection=native_forbid_live_audit=true;
    assert(kernel_irq_read(later) && !memcmp(old,later,sizeof(old)));
    forbid_inspection=native_forbid_live_audit=false;
    assert(user_space_return(repeated));assert(mmu_kernel_valid());
  }
  uint64_t invalidations=native_invalidations;
  assert(user_space_destroy(a)==USER_SPACE_OK);
  assert(native_invalidations==invalidations+1);
  assert(user_space_destroy(a)==USER_SPACE_REJECTED);
  assert(user_space_destroy(b)==USER_SPACE_OK);
  page_stats_t after=factory_stats();assert(!memcmp(&after,&baseline,sizeof(after)));
  extern bool development_space_factory_run(void);
  assert(development_space_factory_run());assert(mmu_kernel_valid());
  extern void native_factory_ram_base(paddr_t);
  native_factory_ram_base(0x100000000ULL);
  physmem_map_t high={.bank_count=2,.reservation_count=1,
    .banks={{0,0x310000},{0x100000000ULL,64*4096}},
    .reservations={{0,0x310000,PHYSMEM_RESERVED_KERNEL}}};
  assert(page_init(&high));page_stats_t high_before=factory_stats();
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK && user_space_create(test_application(),USER_SPACE_APPLICATION,&b)==USER_SPACE_OK);
  assert(user_space_borrow(a,&x) && user_space_borrow(b,&y));
  assert(x.space->stack.physical.start>=0x100000000ULL &&
      x.space->space->root_physical>=0x100000000ULL);
  assert(mmu_activate_borrowed_space(x) && user_space_mapping_probe(x,y));
  assert(mmu_restore_kernel_space() && user_space_return(x) && user_space_return(y));
  assert(user_space_destroy(a)==USER_SPACE_OK && user_space_destroy(b)==USER_SPACE_OK);
  after=factory_stats();assert(!memcmp(&after,&high_before,sizeof(after)));
  // Newly free low RAM is valid backing too; no linked-slot PA assumption.
  native_factory_ram_base(0x1000);
  physmem_map_t low={.bank_count=2,.reservation_count=2,
    .banks={{0,0x41000},{0x80000,0x27c000}},
    .reservations={{0,4096,PHYSMEM_RESERVED_LOW_PAGE},
      {0x80000,0x27c000,PHYSMEM_RESERVED_KERNEL}}};
  assert(page_init(&low));page_stats_t low_before=factory_stats();
  assert(low_before.free_pages==64);
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK &&
      user_space_create(test_application(),USER_SPACE_APPLICATION,&b)==USER_SPACE_OK);
  assert(user_space_borrow(a,&x) && user_space_borrow(b,&y));
  assert(x.space->space->root_physical<user_space_boot_layout()->kernel.start &&
      kernel_user_alias_fault(x.space,x.space->stack.physical.start)==7);
  assert(mmu_activate_borrowed_space(x) && user_space_mapping_probe(x,y));
  assert(mmu_restore_kernel_space() && user_space_return(x) && user_space_return(y));
  assert(user_space_destroy(a)==USER_SPACE_OK && user_space_destroy(b)==USER_SPACE_OK);
  after=factory_stats();assert(!memcmp(&after,&low_before,sizeof(after)));
  native_factory_ram_base(0x310000);assert(page_init(&map));
  assert(mmu_kernel_valid());
  extern void process_identity_exhaustion_test(void);
  process_identity_exhaustion_test();
  factory_injection_clear();
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK);
  assert(user_space_borrow(a,&x));
  paddr_t held_root=x.space->space->root_physical;
  assert(user_space_return(x));
  fail_release=3;uint64_t tlb_before=native_invalidations;
  assert(user_space_destroy(a)==USER_SPACE_CORRUPT &&
      native_invalidations==tlb_before+1 && kernel_roots_current()->count==1);
  assert(user_space_destroy(a)==USER_SPACE_CORRUPT &&
      !mmu_activate_borrowed_space(x) && page_allocation_valid(held_root,1));
  after=factory_stats();assert(after.allocated_pages==baseline.allocated_pages+8);
  assert(mmu_kernel_valid());assert(mmu_kernel_valid());
  puts("Factory invariant failure: unreachable metadata, 8 owned pages held, no false reclamation PASS");
  factory_injection_clear();unexpected_selection=true;
  untouched=(user_space_ref_t){9,99};
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&untouched)==USER_SPACE_CORRUPT && !free_calls &&
      untouched.slot==9 && untouched.generation==99);
  after=factory_stats();assert(after.allocated_pages==baseline.allocated_pages+18);
  // Restore only modeled hardware to finish the invariant checks. The
  // factory cannot recycle either quarantined record or its held ledger.
  kernel_root_write(mmu_kernel_address_space()->root_physical);
  unexpected_selection=false;
  assert(mmu_kernel_valid());assert(mmu_kernel_valid());
  puts("Factory unexpected root: all candidate pages held, no unsafe rollback PASS");
  puts("Runtime factory: real allocation/rollback/registry/borrow/destruction PASS");
}
