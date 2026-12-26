#include "development.h"
#include "user_space_factory.h"
#include "development_procedures.h"
#include "el0_diag_support.h"
#include "console_output.h"
#include "kernel_status.h"
#include "kernel_roots.h"
#include "page.h"
#include "terminal.h"
#include "timer.h"
#include "string.h"

// Fixed live-fixture snapshots, not historical observation authority.
static unsigned char saved_data[2][EL0_APP_DATA_BYTES];
static unsigned char saved_stack[2][EL0_STACK_BYTES];
static uint64_t saved_tables[2][KERNEL_USER_TABLES][MMU_TABLE_ENTRIES];
static unsigned char saved_desc[2][sizeof(user_space_t)];
static unsigned char saved_space[2][sizeof(mmu_address_space_t)];
static unsigned char saved_refs[2][KERNEL_USER_TABLES*sizeof(mmu_table_ref_t)];
static void snapshot(void) {
  for (unsigned int n=0; n<2; n++) {
    const user_space_t *s=user_space_static(n);
    memcpy(saved_data[n],s->writable.alias,sizeof(saved_data[n]));
    memcpy(saved_stack[n],s->stack.alias,sizeof(saved_stack[n]));
    memcpy(saved_desc[n],s,sizeof(*s));
    memcpy(saved_space[n],s->space,sizeof(*s->space));
    memcpy(saved_refs[n],s->tables,sizeof(saved_refs[n]));
    for (unsigned int t=0; t<KERNEL_USER_TABLES; t++)
      memcpy(saved_tables[n][t],s->tables[t].entries,MMU_PAGE_SIZE);
  }
}
static bool preserved(void) {
  for (unsigned int n=0; n<2; n++) {
    const user_space_t *s=user_space_static(n);
    if (memcmp(saved_desc[n],s,sizeof(*s)) ||
        memcmp(saved_space[n],s->space,sizeof(*s->space)) ||
        memcmp(saved_refs[n],s->tables,sizeof(saved_refs[n])) ||
        memcmp(saved_data[n],s->writable.alias,sizeof(saved_data[n])) ||
        memcmp(saved_stack[n],s->stack.alias,sizeof(saved_stack[n])))
      return false;
    for (unsigned int t=0; t<KERNEL_USER_TABLES; t++)
      if (memcmp(saved_tables[n][t],s->tables[t].entries,MMU_PAGE_SIZE))
        return false;
  }
  return true;
}
static bool initialized(const user_space_t *s) {
  const application_image_t *i=s->image;
  uint64_t offset=i->data_start-i->writable.start;
  for (unsigned int n=0; n<EL0_APP_DATA_BYTES; n++) {
    unsigned char expected=n>=offset && n-offset<i->data_size ?
        i->data_template[n-offset] : 0;
    if (s->writable.alias[n]!=expected) return false;
  }
  for (unsigned int n=0; n<EL0_STACK_BYTES; n++)
    if (s->stack.alias[n]) return false;
  return true;
}
static uint64_t audit_cost(bool *valid) {
  uint64_t before=timer_now_us();
  for (unsigned int n=0; n<8; n++) *valid &= mmu_kernel_valid();
  return timer_now_us()-before;
}
// Also run natively against the actual factory/registry/allocator.
bool development_space_factory_run(void) {
  if (!el0_diag_idle_ready() || !el0_diag_contexts_empty() ||
      !el0_context_foreground_quiescent() ||
      terminal_get_info().state != TERMINAL_KERNEL) return false;
  page_stats_t baseline, after;
  if (!page_get_stats(&baseline)) return false;
  snapshot();
  bool pass=true;
  uint64_t empty_cost=audit_cost(&pass), populated_cost=0;
  user_space_ref_t a={0}, b={0};
  user_space_borrow_t x={0}, y={0};
  bool held_x=false, held_y=false;
  if (pass) pass=user_space_create(development_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK;
  if (pass) pass=user_space_create(development_application(),USER_SPACE_APPLICATION,&b)==USER_SPACE_OK;
  if (pass) {held_x=user_space_borrow(a,&x);pass=held_x;}
  if (pass) {held_y=user_space_borrow(b,&y);pass=held_y;}
  if (pass) {
    populated_cost=audit_cost(&pass);
    mmu_descriptor_info_t tx,ty;
    pass &= page_get_stats(&after) &&
        after.allocated_pages==baseline.allocated_pages+20 &&
        x.space->image==y.space->image &&
        x.space->stack.physical.start!=y.space->stack.physical.start &&
        x.space->writable.physical.start!=y.space->writable.physical.start &&
        mmu_space_inspect(x.space->space,x.space->image->text.start,&tx) &&
        mmu_space_inspect(y.space->space,y.space->image->text.start,&ty) &&
        tx.physical_address==ty.physical_address &&
        initialized(x.space) && initialized(y.space);
  }
  for (unsigned int round=0; pass && round<8; round++) {
    uint64_t flags=kernel_irq_lock();
    pass=mmu_activate_borrowed_space(x) && user_space_mapping_probe(x,y) &&
        mmu_activate_borrowed_space(y) && user_space_mapping_probe(y,x);
    if (!mmu_restore_kernel_space()) kernel_root_fatal();
    kernel_irq_unlock(flags);
    if (!pass) break;
    paddr_t root=x.space->space->root_physical;
    paddr_t data=x.space->writable.physical.start;
    paddr_t stack=x.space->stack.physical.start;
    memset(x.space->writable.alias,0xa5,EL0_APP_DATA_BYTES);
    memset(x.space->stack.alias,0x5a,EL0_STACK_BYTES);
    user_space_borrow_t stale=x;
    user_space_ref_t old=a;
    pass=user_space_return(x); held_x=!pass;
    if (pass) {pass=user_space_destroy(a)==USER_SPACE_OK;if(pass)a.generation=0;}
    if (pass) pass=user_space_create(development_application(),USER_SPACE_APPLICATION,&a)==USER_SPACE_OK;
    if (pass) {held_x=user_space_borrow(a,&x);pass=held_x;}
    if (pass) pass=a.generation!=old.generation &&
        x.space->space->root_physical==root &&
        x.space->writable.physical.start==data &&
        x.space->stack.physical.start==stack &&
        !mmu_activate_borrowed_space(stale) &&
        user_space_destroy(old)==USER_SPACE_REJECTED &&
        initialized(x.space) && initialized(y.space) && preserved();
    console_printf("Factory selection/reuse round %u: %s\n",round,
        pass ? "PASS" : "FAIL");
  }
  if (held_x) pass=user_space_return(x) && pass;
  if (held_y) pass=user_space_return(y) && pass;
  if (a.generation) pass=(user_space_destroy(a)==USER_SPACE_OK) && pass;
  if (b.generation) pass=(user_space_destroy(b)==USER_SPACE_OK) && pass;
  pass &= preserved() && page_get_stats(&after) &&
      !memcmp(&after,&baseline,sizeof(after)) && mmu_kernel_valid();
  console_printf("Full MMU audit, 8 calls, empty/two runtime spaces us: %llu/%llu\n",
      (unsigned long long)empty_cost,(unsigned long long)populated_cost);
  return pass;
}
void development_space_factory(void) {
  bool pass=development_space_factory_run();
  console_printf("Allocator-backed space factory: %s\n",pass ? "PASS" : "FAIL");
}
