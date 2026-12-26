#include "kernel_user_code.h"
#include "application_image.h"
#include "kernel_address.h"

bool kernel_user_instruction_valid(const user_space_t *space,
    vaddr_t pc, paddr_t *physical) {
  if (!physical || !user_space_owned(space) || (pc & 3U))
    return false;
  paddr_t expected;
  if (pc >= space->diagnostic.range.start &&
      pc < space->diagnostic.range.end) {
    if (!space->diagnostic.executable) return false;
    // The static diagnostic policy retains its low VMA == PA contract.
    expected = space->diagnostic.physical + pc - space->diagnostic.range.start;
  } else {
    const application_immutable_t *text = &space->image->text;
    paddr_t base;
    if (!application_image_descriptor_valid(space->image) ||
        pc < text->start || pc >= text->end ||
        !kernel_pointer_physical(text->backing,
            text->mapping_end - text->start, &base))
      return false;
    expected = base + pc - text->start;
  }
  mmu_descriptor_info_t info;
  if (!mmu_space_inspect(space->space, pc, &info) ||
      info.kind != MMU_DESC_PAGE ||
      info.physical_address != expected || info.access_permissions != 3U ||
      !info.access_flag || !info.pxn || info.uxn ||
      info.attr_index != MMU_ATTR_NORMAL_WB ||
      ((info.leaf_descriptor >> 8) & 3U) != 3U)
    return false;
  *physical = expected;
  return true;
}

unsigned int kernel_user_alias_fault(const user_space_t *space,
    vaddr_t address) {
  if (!space) return 0;
  vaddr_t code = space->diagnostic.range.start;
  if (address >= MMU_L1_SIZE ||
      (space->diagnostic.executable && address >= code &&
       address < space->diagnostic.range.end))
    return 0;
  return address / MMU_BLOCK_SIZE == code / MMU_BLOCK_SIZE ? 7U : 6U;
}
