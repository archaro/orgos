#include "el0_stack.h"
#include "kernel_user_code.h"

static bool user_translation(const user_space_t *space, vaddr_t va,
    paddr_t pa, bool write, bool denied) {
  mmu_translation_t result;
  return mmu_translate_user(va, write, &result) &&
      (denied ? result.fault && kernel_user_alias_fault(space, va) &&
       result.fault_status == kernel_user_alias_fault(space, va) :
       !result.fault && result.physical_address == pa);
}

bool el0_stack_probe(const user_space_t *space, const user_space_t *peer,
    el0_stack_probe_t *probe) {
  if (!probe) return false;
  *probe = (el0_stack_probe_t){.checked = true};
  if (!user_space_owned(space) || (peer && !user_space_owned(peer)) ||
      !application_image_descriptor_valid(space->image) ||
      (peer && space->space == peer->space) ||
      mmu_current_root() != space->space->root_physical)
    return false;
  paddr_t backing = space->stack.physical.start;
  vaddr_t start = space->image->stack.start;
  vaddr_t top = space->image->stack.end;
  mmu_descriptor_info_t info;
  if (!mmu_inspect(start, &info) || info.kind != MMU_DESC_PAGE ||
      info.physical_address != backing || info.access_permissions != 1U ||
      !info.access_flag || !info.pxn || !info.uxn || info.attr_index != 2U ||
      ((info.leaf_descriptor >> 8) & 3U) != 3U)
    return false;
  mmu_translation_t read, write;
  if (!mmu_translate_user(start, false, &read) ||
      !mmu_translate_user(start, true, &write))
    return false;
  probe->read_physical = read.physical_address;
  probe->write_physical = write.physical_address;
  if (read.fault || write.fault || read.physical_address != backing ||
      write.physical_address != backing)
    return false;
  if (!user_translation(space, top - 1U, backing + 4095U, false, false) ||
      !user_translation(space, top - 1U, backing + 4095U, true, false))
    return false;
  const paddr_t aliases[] = {backing, peer ? peer->stack.physical.start : 0};
  for (unsigned int i = 0; i < (peer ? 2U : 1U); i++) {
    if (!mmu_inspect(aliases[i], &info) || info.kind != MMU_DESC_UNMAPPED)
      return false;
    for (unsigned int write_access = 0; write_access < 2U; write_access++) {
      if (!user_translation(space, aliases[i], 0, write_access, true) ||
          !user_translation(space, aliases[i] + 4095U, 0, write_access, true))
        return false;
    }
  }
  probe->valid = true;
  return true;
}
