#include "kernel_user_code.h"
#include "development_config.h"
#include "application_image.h"
#include "kernel_address.h"

extern char __el0_text_start[], __el0_text_end[];

bool kernel_user_instruction_valid(const mmu_address_space_t *space,
    vaddr_t pc, paddr_t *physical) {
  if (!space || !physical || (pc & 3U))
    return false;
  paddr_t expected;
  if (pc >= (uintptr_t)__el0_text_start && pc < (uintptr_t)__el0_text_end) {
    if (!ORGOS_DEVELOPMENT) return false;
    expected = pc; // Established low diagnostic VMA == PA contract.
  } else {
    const application_immutable_t *text = &application_image.text;
    paddr_t base;
    if (!application_image_valid() || pc < text->start || pc >= text->end ||
        !kernel_pointer_physical(text->backing,
            text->mapping_end - text->start, &base))
      return false;
    expected = base + pc - text->start;
  }
  mmu_descriptor_info_t info;
  if (!mmu_space_inspect(space, pc, &info) || info.kind != MMU_DESC_PAGE ||
      info.physical_address != expected || info.access_permissions != 3U ||
      !info.access_flag || !info.pxn || info.uxn ||
      info.attr_index != MMU_ATTR_NORMAL_WB ||
      ((info.leaf_descriptor >> 8) & 3U) != 3U)
    return false;
  *physical = expected;
  return true;
}

unsigned int kernel_user_alias_fault(vaddr_t address) {
  vaddr_t code = (uintptr_t)__el0_text_start;
  if (address >= MMU_L1_SIZE ||
      (address >= code && address < (uintptr_t)__el0_text_end))
    return 0;
  return address / MMU_BLOCK_SIZE == code / MMU_BLOCK_SIZE ? 7U : 6U;
}
