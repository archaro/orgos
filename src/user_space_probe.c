#include "user_space_factory.h"
#include "mmu.h"
#include "kernel_map.h"
#include "kernel_address.h"
#include "el0_stack.h"

static bool translation(vaddr_t va, paddr_t expected, bool write, bool deny) {
  mmu_translation_t t;
  return mmu_translate_user(va, write, &t) &&
      (deny ? t.fault : !t.fault && t.physical_address == expected);
}
static bool region(application_range_t r, paddr_t pa, bool writable) {
  if (r.end <= r.start) return false;
  for (vaddr_t v = r.start; v < r.end; v += MMU_PAGE_SIZE) {
    paddr_t p = pa + v-r.start;
    if (!translation(v,p,false,false) ||
        !translation(v,p,true,!writable) ||
        !translation(v+4095,p+4095,false,false) ||
        !translation(v+4095,p+4095,true,!writable)) return false;
  }
  return true;
}
static bool aliases(paddr_t first, paddr_t end) {
  for (paddr_t pa = first; pa < end; pa += MMU_PAGE_SIZE) {
    vaddr_t high;
    if (!kernel_ram_address(pa, MMU_PAGE_SIZE, &high) ||
        !translation(pa,0,false,true) || !translation(pa,0,true,true) ||
        !translation(high,0,false,true) || !translation(high,0,true,true))
      return false;
  }
  return true;
}
bool user_space_mapping_probe(user_space_borrow_t selected,
    user_space_borrow_t peer) {
  if (!user_space_lease_valid(selected) || !user_space_lease_valid(peer) ||
      selected.space == peer.space ||
      mmu_current_root() != selected.space->space->root_physical ||
      !kernel_user_valid(selected.space)) return false;
  const user_space_t *s = selected.space, *p = peer.space;
  const application_image_t *i = s->image;
  el0_stack_probe_t stack;
  paddr_t text, constants;
  if ((!el0_stack_probe(s,&stack) || !el0_stack_peer_probe(s,p)) ||
      !kernel_pointer_physical(i->text.backing,
          i->text.mapping_end-i->text.start,&text) ||
      !kernel_pointer_physical(i->constants.backing,
          i->constants.mapping_end-i->constants.start,&constants) ||
      !region((application_range_t){i->text.start,i->text.mapping_end},
          text,false) ||
      !region((application_range_t){i->constants.start,i->constants.mapping_end},
          constants,false) || !region(i->writable,s->writable.physical.start,true) ||
      !translation(i->stack.start-MMU_PAGE_SIZE,0,false,true) ||
      !translation(i->stack.start-MMU_PAGE_SIZE,0,true,true) ||
      !translation(i->writable.end,0,false,true) ||
      !translation(i->writable.end,0,true,true)) return false;
  const user_space_t *owners[] = {s,p};
  for (unsigned int n=0; n<2; n++) {
    const user_space_t *d=owners[n];
    if (!aliases(d->writable.physical.start,d->writable.physical.end) ||
        !aliases(d->stack.physical.start,d->stack.physical.end)) return false;
    for (unsigned int t=0; t<KERNEL_USER_TABLES; t++)
      if (!aliases(d->tables[t].physical,
          d->tables[t].physical+MMU_PAGE_SIZE)) return false;
  }
  return true;
}
