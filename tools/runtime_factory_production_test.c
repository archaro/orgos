#include "process_reference_test.h"
// The same checked image and actual allocator/registry/process/factory code,
// compiled without development executable mappings or process entry fixtures.
#define main process_capacity_checks
#include "application_capacity_test.c"
#undef main
#include "page.h"
int main(void) {
  assert(process_capacity_checks()==0);
  native_factory_registry_init();
  for(unsigned int n=0;n<PROCESS_CAPACITY;n++)assert(el0_context_empty(n));
  physmem_map_t map={.bank_count=1,.reservation_count=1,
    .banks={{0,0x350000}},.reservations={{0,0x310000,PHYSMEM_RESERVED_KERNEL}}};
  assert(page_init(&map));page_stats_t before,after;
  assert(page_get_stats(&before));
  user_space_ref_t a,b;
  user_space_ref_t unavailable={7,99};
  assert(user_space_create(test_application(),USER_SPACE_DIAGNOSTIC,&unavailable)==USER_SPACE_REJECTED &&
      unavailable.slot==7 && unavailable.generation==99);
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK && user_space_create(test_application(),USER_SPACE_APPLICATION,&b)==USER_SPACE_OK);
  user_space_borrow_t x,y;
  assert(user_space_borrow(a,&x) && user_space_borrow(b,&y));
  mmu_descriptor_info_t info;
  assert(!x.space->diagnostic.executable &&
      mmu_space_inspect(x.space->space,x.space->diagnostic.range.start,&info) &&
      info.kind==MMU_DESC_UNMAPPED && kernel_user_valid(x.space));
  assert(mmu_activate_borrowed_space(x) && user_space_mapping_probe(x,y));
  assert(mmu_restore_kernel_space());
  assert(user_space_return(x) && user_space_return(y));
  assert(user_space_destroy(a)==USER_SPACE_OK && user_space_destroy(b)==USER_SPACE_OK);
  assert(page_get_stats(&after) && !memcmp(&before,&after,sizeof(before)));
  assert(kernel_roots_current()->count==KERNEL_PERMANENT_ROOTS && mmu_kernel_valid());
  process_ref_t processes[PROCESS_CAPACITY];
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    const application_t *application=application_catalogue_at(n%application_catalogue_count());
    assert(el0_context_create_application(n,application,&processes[n])==PROCESS_OK);
    const user_space_t *space=el0_context_space(processes[n]);
    exception_frame_t frame;
    assert(space && space->image==&application->image && !space->diagnostic.executable &&
        el0_context_get_frame(n,&frame) && frame.elr==application->image.entry &&
        !memcmp(space->writable.alias,application->image.data_template,application->image.data_size));
  }
  assert(kernel_roots_current()->count==KERNEL_PERMANENT_ROOTS+PROCESS_CAPACITY);
  assert(user_space_create(test_application(),USER_SPACE_APPLICATION,&unavailable)==USER_SPACE_UNAVAILABLE);
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) {
    const user_space_t *space=el0_context_space(processes[n]);
    assert(mmu_activate_process_space(processes[n]));
    assert(mmu_space_inspect(space->space,space->diagnostic.range.start,&info) &&
        info.kind==MMU_DESC_UNMAPPED && kernel_user_valid(space));
    assert(mmu_restore_kernel_space());
  }
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) assert(native_retire(processes[n]));
  assert(page_get_stats(&after) && !memcmp(&before,&after,sizeof(before)));
  printf("Production configured capacity %u: full process construction/selection/release PASS\n",PROCESS_CAPACITY);
  puts("Production factory: actual construction/probes/release, diagnostic RX excluded PASS");
}
