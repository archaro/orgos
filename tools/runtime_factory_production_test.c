// The same linked image/static fixtures and actual allocator/registry/factory,
// compiled without development executable mappings or process entry fixtures.
#define main static_capacity_checks
#include "application_capacity_test.c"
#undef main
#include "page.h"
int main(void) {
  assert(static_capacity_checks()==0);
  native_factory_registry_init();
  for(unsigned int n=0;n<2;n++)assert(el0_context_reset(test_reference(n)));
  physmem_map_t map={.bank_count=1,.reservation_count=1,
    .banks={{0,0x350000}},.reservations={{0,0x310000,PHYSMEM_RESERVED_KERNEL}}};
  assert(page_init(&map));page_stats_t before,after;
  assert(page_get_stats(&before));
  user_space_ref_t a,b;
  assert(user_space_create(&a)==USER_SPACE_OK && user_space_create(&b)==USER_SPACE_OK);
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
  assert(kernel_roots_current()->count==3 && mmu_kernel_valid());
  puts("Production factory: actual construction/probes/release, diagnostic RX excluded PASS");
}
