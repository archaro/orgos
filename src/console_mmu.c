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

static void irq_report(void) {
  kernel_irq_record_t r[2];
  if (!kernel_irq_read(r)) {
    console_puts("IRQ regime: INVALID\n");
    return;
  }
  for (unsigned int i = 0; i < 2; i++) {
    console_printf("  %s IRQ: %s\n", i ? "EL0" : "EL1h",
        !r[i].observed ? "NOT OBSERVED" : r[i].verified ? "PASS" : "FAIL");
    if (!r[i].observed)
      continue;
    console_printf("  Interrupt source: %u\n", r[i].source);
    value("Vector instruction", r[i].entry);
    value("High C handler PC", r[i].handler);
    value("Handler hardware PA", r[i].handler_pa);
    value("Handler SP", r[i].sp);
    value("Stack PA (SP-16)", r[i].stack_pa);
    value("Interrupted PC", r[i].frame.elr);
    value("Interrupted PA", r[i].interrupted_pa);
    console_printf("  Handler/EOI completed: %s\n",
        r[i].complete ? "YES" : "NO");
    console_printf("  Return policy: %s\n", r[i].redirected ?
        "owned watchdog continuation" : "preserved interrupted execution");
  }
}

static bool idle_kernel(mmu_info_t *info) {
  mmu_get_info(info);
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  return mmu_kernel_valid() && idle && info->ttbr0 == idle->root_physical;
}

static void inspect(void) {
  mmu_info_t i;
  bool valid = idle_kernel(&i);
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  console_printf("Higher-half kernel: %s\n",
      valid ? "ACTIVE / VERIFIED" : "INVALID");
  kernel_observation_t o;
  kernel_observe(&o);
  translation("Observed kernel C PC", o.pc, false);
  translation("Current EL1 SP", o.sp, true);
  translation("Foreground PC", kernel_foreground_observation.pc, false);
  value("TTBR0_EL1 (current)", i.ttbr0);
  if (idle) value("Idle TTBR0 root", idle->root_physical);
  value("TTBR1_EL1 (kernel)", i.ttbr1);
  value("Physical image end", (uintptr_t)__image_phys_end);
  value("Supported image end", KERNEL_IMAGE_LIMIT);
  value("Protected end", kernel_image_blocks((uintptr_t)__image_phys_end) *
      KERNEL_IMAGE_BLOCK_SIZE);
  const mmu_address_space_t *upper = mmu_high_address_space();
  console_printf("  Upper tables: %u reserved, %u registered\n",
      KERNEL_UPPER_TABLE_CAPACITY, upper ? (unsigned int)upper->table_count : 0);
  value("TCR_EL1", i.tcr);
  value("MAIR_EL1", i.mair);
  value("VBAR_EL1", kernel_read_vbar());
  value("Stack base", (uintptr_t)__stack_bottom);
  value("Stack top", (uintptr_t)__stack_top);
  console_printf("  Privileged TTBR0 identity mappings: %s\n",
      valid ? "NONE (verified)" : "INVALID");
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

static void audit_report(void) {
  mmu_audit_info_t info;
  mmu_audit_read(&info);
  console_printf("MMU public validity audits: %s\n",
      info.active ? "MEASURING" : "STOPPED");
  console_printf("  Calls: %llu; failures: %llu\n",
      (unsigned long long)info.calls, (unsigned long long)info.failures);
  console_printf("  Masked audit time: total=%llu us; mean=%llu us; "
      "max=%llu us\n", (unsigned long long)info.total_us,
      (unsigned long long)(info.calls ? info.total_us / info.calls : 0),
      (unsigned long long)info.max_us);
  console_puts("  Includes counter-read cost; excludes root-switch audits "
      "and lock/unlock.\n");
}

void cmd_kmap(const char *args) {
  if (console_arg_end(args)) {
    inspect();
  } else if (console_arg_command(&args, "test")) {
    execution_test();
    application_mapping_test();
  } else if (console_arg_word(&args, "audit")) {
    if (console_arg_command(&args, "start")) {
      mmu_audit_start();
    } else if (console_arg_command(&args, "stop")) {
      mmu_audit_stop();
    } else if (!console_arg_end(args) &&
        !console_arg_command(&args, "status")) {
      console_puts("Usage: kmap audit [start | stop | status]\n");
      return;
    }
    audit_report();
  } else {
    console_puts("Usage: kmap [test | audit [start | stop | status]]\n");
  }
}

void cmd_irq(const char *args) {
  if (console_arg_command(&args, "arm")) {
    mmu_info_t info;
    if (!idle_kernel(&info)) {
      console_puts("IRQ observation refused: INVALID kernel regime.\n");
      return;
    }
    kernel_irq_arm();
    console_puts("IRQ observation ARMED.\n");
    return;
  }
  if (!console_arg_end(args)) {
    console_puts("Usage: irq [arm]\n");
    return;
  }
  console_printf("Interrupts handled: %llu\nUART RX overruns : %u\n"
      "UART RX discards : %u\n", (unsigned long long)irq_count(),
      uart_rx_overruns(), uart_rx_discards());
  irq_report();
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
