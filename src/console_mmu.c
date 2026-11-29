#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "kernel_status.h"
#include "kernel_address.h"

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
    value("Vector instruction", r[i].entry);
    value("High C handler PC", r[i].handler);
    value("Handler hardware PA", r[i].handler_pa);
    value("Handler SP", r[i].sp);
    value("Stack PA (SP-16)", r[i].stack_pa);
    value("Interrupted PC", r[i].frame.elr);
    value("Interrupted PA", r[i].interrupted_pa);
    console_printf("  Handler/EOI completed: %s\n",
        r[i].complete ? "YES" : "NO");
  }
}

static void inspect(void) {
  bool valid = mmu_kernel_valid();
  console_printf("Higher-half kernel: %s\n",
      valid ? "ACTIVE / VERIFIED" : "INVALID");
  mmu_info_t i;
  mmu_get_info(&i);
  kernel_observation_t o;
  kernel_observe(&o);
  translation("Observed kernel C PC", o.pc, false);
  translation("Current EL1 SP", o.sp, true);
  translation("Foreground PC", kernel_foreground_observation.pc, false);
  value("TTBR0_EL1 (empty kernel root)", i.ttbr0);
  value("TTBR1_EL1 (kernel)", i.ttbr1);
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
  value("Result (expected 42)", answer);
  for (unsigned int i = 0; i < 3; i++) {
    translation("Observed C PC", o[i].pc, false);
    translation("Observed stack", o[i].sp, true);
  }
}

void cmd_kmap(const char *args) {
  if (console_arg_word(&args, "vectors")) {
    if (console_arg_word(&args, "irq")) {
      if (console_arg_word(&args, "arm") && console_arg_end(args)) {
        kernel_irq_arm();
        console_puts("IRQ observation ARMED.\n");
      } else if (console_arg_end(args)) {
        irq_report();
      } else {
        console_puts("Usage: kmap vectors irq [arm]\n");
      }
      return;
    }
    if (console_arg_word(&args, "test") && console_arg_end(args)) {
      uint64_t failures = exception_test();
      kernel_observation_t v, h;
      bool seen = kernel_sync_read(&v, &h);
      console_printf("High vector SVC test: %s\n",
          !failures && seen ? "PASS" : "FAIL");
      if (seen) {
        translation("Observed vector PC", v.pc, false);
        translation("Observed high C handler", h.pc, false);
        translation("Observed handler SP", h.sp, true);
        translation("Handler stack word (SP-16)", h.sp-16, true);
      }
    } else if (console_arg_end(args)) {
      inspect();
    } else {
      console_puts("Usage: kmap vectors [test | irq [arm]]\n");
    }
    return;
  }
  if (console_arg_word(&args, "runtime") && console_arg_end(args)) {
    inspect();
    irq_report();
    return;
  }
  bool code = console_arg_word(&args, "code") ||
      console_arg_word(&args, "fixed");
  if (!code)
    (void)console_arg_word(&args, "stack");
  if (console_arg_word(&args, "test") && console_arg_end(args)) {
    execution_test();
  } else if (console_arg_end(args) && !code) {
    inspect();
  } else {
    console_puts("Usage: kmap [runtime | test | code test | fixed test | "
        "stack [test] | vectors [test | irq [arm]]]\n");
  }
}
