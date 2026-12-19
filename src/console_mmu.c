#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "kernel_status.h"
#include "kernel_address.h"
#include "irq.h"
#include "uart.h"
#include "application_diag.h"
#include "kernel_image_layout.h"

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
  application_mapping_test();
}
