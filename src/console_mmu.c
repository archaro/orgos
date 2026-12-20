#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "kernel_status.h"
#include "kernel_address.h"
#include "irq.h"
#include "uart.h"
#include "application_diag.h"
#include "kernel_image_layout.h"
#include "kernel_map.h"

extern char __image_phys_end[];

extern char __stack_bottom[], __stack_top[];

static void value(const char *name, uint64_t n) {
  console_printf("  %s: 0x", name);
  console_puthex64(n);
  console_putc('\n');
}

static void translation(const char *name, uint64_t va, bool write) {
  mmu_translation_t t;
  bool ok = write ? mmu_translate_write(va, &t) : mmu_translate(va, &t);
  value(name, va);
  if (ok && !t.fault)
    value("Hardware PA", t.physical_address);
  else
    console_puts("  Translation: FAULT\n");
}

static void execution_test(void) {
  kernel_observation_t o[3];
  uint64_t answer;
  bool pass = kernel_execution_probe(o, &answer);
  console_printf("High kernel execution/stack test: %s\n",
      pass ? "PASS" : "FAIL");
  console_printf("  Calculation result: %llu (expected 42)\n",
      (unsigned long long)answer);
  for (unsigned int i = 0; i < 3; i++) {
    translation("Observed C PC", o[i].pc, false);
    translation("Observed stack", o[i].sp, true);
  }
}

// Fixed RAM-boundary procedure: translation probes, never target loads.
// Expected coverage comes from the inventory, not the inspected leaves.
static void ram_page_test(const physmem_map_t *memory, paddr_t pa,
    unsigned int *failures) {
  bool ram = false;
  for (unsigned int i = 0; i < memory->bank_count; i++)
    if (pa >= memory->banks[i].address &&
        pa - memory->banks[i].address < memory->banks[i].size) ram = true;
  bool device = (pa >= 0xfc000000ULL && pa < 0x100000000ULL) ||
      (pa >= 0x600000000ULL && pa < 0x604000000ULL);
  mmu_descriptor_info_t leaf;
  mmu_translation_t read, write;
  uint64_t va = MMU_TTBR1_BASE + pa;
  bool ok = mmu_inspect(va, &leaf) && mmu_translate(va, &read) &&
      mmu_translate_write(va, &write);
  if (ok && (ram || device))
    ok = leaf.kind != MMU_DESC_UNMAPPED && !read.fault &&
        read.physical_address == pa && leaf.physical_address == pa &&
        leaf.attr_index == (ram ? MMU_ATTR_NORMAL_WB : MMU_ATTR_DEVICE) &&
        !(leaf.access_permissions & 1U) && leaf.uxn &&
        (leaf.read_only ? write.fault :
            !write.fault && write.physical_address == pa);
  else if (ok)
    ok = leaf.kind == MMU_DESC_UNMAPPED && read.fault && write.fault;
  *failures += !ok;
  console_printf("  PA 0x%016llx expected %s: %s\n",
      (unsigned long long)pa, ram ? "RAM" : device ? "Device" : "absent",
      ok ? "PASS" : "FAIL");
}

static void ram_test(void) {
  const physmem_map_t *memory = physmem_get_map();
  const mmu_address_space_t *upper = mmu_high_address_space();
  if (!memory || !upper || !kernel_ram_valid(memory)) {
    console_puts("RAM boundary test: FAIL (inventory or upper root)\n");
    return;
  }
  unsigned int failures = !mmu_kernel_valid();
  console_puts("RAM boundary translation probes (no target access):\n");
  for (unsigned int i = 0; i < memory->bank_count; i++) {
    paddr_t start = memory->banks[i].address;
    paddr_t end = start + memory->banks[i].size;
    if (start) ram_page_test(memory, start - MMU_PAGE_SIZE, &failures);
    ram_page_test(memory, start, &failures);
    ram_page_test(memory, end - MMU_PAGE_SIZE, &failures);
    ram_page_test(memory, end, &failures);
  }
  console_printf("RAM boundaries and structural audit: %s "
      "(%u failures, %llu active upper tables)\n",
      failures ? "FAIL" : "PASS", failures,
      (unsigned long long)upper->table_count);
}

void cmd_svc(const char *args) {
  if (!console_arg_end(args)) {
    console_puts("Usage: svc\n");
    return;
  }
  uint64_t failures = exception_test();
  kernel_observation_t vector, handler;
  bool verified = kernel_sync_read(&vector, &handler);
  if (!failures && verified) {
    console_puts("EL1 SVC context test: PASS (x0-x30, SP, NZCV, DAIF)\n");
  } else {
    console_puts("EL1 SVC context test: FAIL\n");
    value("Context mismatch mask", failures);
  }
  console_printf("  High vector/handler: %s\n",
      verified ? "VERIFIED" : "NOT VERIFIED");
  if (verified) {
    translation("Observed vector PC", vector.pc, false);
    translation("Observed high C handler", handler.pc, false);
    translation("Observed handler SP", handler.sp, true);
    translation("Handler stack word (SP-16)", handler.sp-16, true);
  }
}

void cmd_kmap(const char *args) {
  if (!console_arg_command(&args, "test")) {
    console_puts("Usage: kmap test (observations and audit: EL0 kmap)\n");
    return;
  }
  execution_test();
  ram_test();
  application_mapping_test();
}
