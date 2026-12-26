#include "kernel_user_code.h"
#include "application_image.h"
#include "kernel_address.h"
#include "string.h"

void kernel_user_instruction_capture(const user_space_t *space,
    vaddr_t pc, instruction_evidence_t *e) {
  *e = (instruction_evidence_t){0};
  if (!user_space_owned(space)) return;
  // Inspection is independent of expected executable content and alignment.
  // An unmapped leaf is a successful inspection with kind UNMAPPED.
  e->inspected = mmu_space_inspect(space->space, pc, &e->actual);
  if (!e->inspected) e->actual = (mmu_descriptor_info_t){0};
  if (pc >= space->diagnostic.range.start &&
      pc < space->diagnostic.range.end) {
    e->expected = space->diagnostic.executable;
    if (e->expected) e->expected_pa = space->diagnostic.physical + pc -
        space->diagnostic.range.start;
  } else {
    const application_immutable_t *text = &space->image->text;
    paddr_t base;
    e->expected = application_image_descriptor_valid(space->image) &&
        pc >= text->start && pc < text->end &&
        kernel_pointer_physical(text->backing,
            text->mapping_end - text->start, &base);
    if (e->expected) e->expected_pa = base + pc - text->start;
  }
  const mmu_descriptor_info_t *i = &e->actual;
  e->valid = e->expected && e->inspected && !(pc & 3U) &&
      i->kind == MMU_DESC_PAGE && i->physical_address == e->expected_pa &&
      i->access_permissions == 3U && i->access_flag && i->pxn && !i->uxn &&
      i->attr_index == MMU_ATTR_NORMAL_WB &&
      ((i->leaf_descriptor >> 8) & 3U) == 3U;
}

bool kernel_user_instruction_valid(const user_space_t *space,
    vaddr_t pc, paddr_t *physical) {
  if (!physical) return false;
  instruction_evidence_t e;
  kernel_user_instruction_capture(space, pc, &e);
  if (!e.valid) return false;
  *physical = e.expected_pa;
  return true;
}

void execution_evidence_capture(execution_evidence_t *e,
    const user_space_t *space, const exception_frame_t *frame) {
  if (!e || !space || !frame || !user_space_owned(space)) return;
  mmu_get_info(&e->machine);
  if (e->image_available) e->image = space->image->identity;
  e->root = space->space->root_physical;
  e->diagnostic = space->diagnostic;
  e->stack_pa = space->stack.physical.start;
  e->stack_end = space->stack.physical.end;
  e->data_pa = space->writable.physical.start;
  e->data_end = space->writable.physical.end;
  e->stack = space->image->stack;
  e->writable = space->image->writable;
  e->text = (application_range_t){space->image->text.start,
      space->image->text.end};
  kernel_user_instruction_capture(space, frame->elr, &e->instruction);
  e->stack_valid = frame->sp == frame->sp_el0 && !(frame->sp & 15U) &&
      frame->sp >= e->stack.start && frame->sp <= e->stack.end;
  e->stack_inspected = mmu_space_inspect(space->space, e->stack.start,
      &e->stack_descriptor);
  if (!e->stack_inspected)
    e->stack_descriptor = (mmu_descriptor_info_t){0};
  const mmu_descriptor_info_t *s = &e->stack_descriptor;
  e->stack_mapping_valid = e->stack_inspected && s->kind == MMU_DESC_PAGE &&
      s->physical_address == e->stack_pa && s->access_permissions == 1U &&
      s->access_flag && s->pxn && s->uxn &&
      s->attr_index == MMU_ATTR_NORMAL_WB &&
      ((s->leaf_descriptor >> 8) & 3U) == 3U;
  e->captured = true;
}

void execution_evidence_finalize(execution_evidence_t *e,
    const exception_frame_t *continuation) {
  e->continuation = *continuation;
  mmu_get_info(&e->returned_machine);
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  extern char __text_start[], __text_end[], __stack_bottom[], __stack_top[];
  mmu_info_t expected = e->machine;
  if (idle) expected.ttbr0 = idle->root_physical;
  e->continuation_valid = idle && e->machine.ttbr0 == e->root &&
      (continuation->spsr & 0x1fU) == 5U && !(continuation->elr & 3U) &&
      continuation->elr >= (uintptr_t)__text_start &&
      continuation->elr < (uintptr_t)__text_end &&
      !(continuation->sp & 15U) &&
      continuation->sp > (uintptr_t)__stack_bottom &&
      continuation->sp <= (uintptr_t)__stack_top &&
      !memcmp(&expected, &e->returned_machine, sizeof(expected));
  e->finalized = true;
}

unsigned int kernel_user_alias_fault(const user_space_t *space,
    vaddr_t address) {
  if (!space) return 0;
  vaddr_t code = space->diagnostic.range.start;
  if (address >= KERNEL_RAM_LIMIT) return 0;
  // CPU-only factory backing can be anywhere in RAM, including above the
  // static image's first GiB. These lower L1 entries are all absent.
  if (address >= MMU_L1_SIZE) return 5U;
  if ((space->diagnostic.executable && address >= code &&
       address < space->diagnostic.range.end))
    return 0;
  return address / MMU_BLOCK_SIZE == code / MMU_BLOCK_SIZE ? 7U : 6U;
}
