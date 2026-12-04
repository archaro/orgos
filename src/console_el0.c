#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "el0_context.h"
#include "el0_test.h"

static void print_el0_memory_fault(const char *name,
                                  const el0_test_fault_t *fault) {
  console_printf("  %s: %s\n", name,
      fault->observed ? ((fault->esr & 0x3cU) == 4U ?
      "TRANSLATION FAULT (verified)" : "PERMISSION FAULT (verified)") : "MISSING");
  console_puts("    ESR_EL1: 0x");
  console_puthex64(fault->esr);
  console_puts("  FAR_EL1: 0x");
  console_puthex64(fault->far);
  console_putc('\n');
}

void cmd_el0(const char *args) {
  if (!console_arg_end(args)) {
    console_puts("Usage: el0\n");
    return;
  }

  if (el0_context_owns_stack(0)) {
    console_puts("EL0 stack is owned by el0ctx; exit or reset it first.\n");
    return;
  }
  el0_test_result_t result = {0};
  bool passed = el0_test_run(&result);
  console_puts("EL0 execution test: ");
  console_puts(passed ? "PASS\n" : "FAIL\n");
  console_printf("  Dedicated mappings : %s\n", result.mappings ? "OK" : "FAIL");
  console_printf("  Calculation result : %llu (expected 42)\n",
      (unsigned long long)result.result);
  console_printf("  SVC round trip     : %s\n",
      result.svc_roundtrip ? "OK" : "FAIL");
  console_printf("  EL1 register fault : %s\n",
      result.privileged_fault ? "EXPECTED" : "MISSING");
  console_printf("  EL0 stack read     : %s\n",
      result.stack_read ? "OK" : "FAIL");
  print_el0_memory_fault("Kernel data read   ",
      &result.memory_faults[EL0_TEST_KERNEL_READ]);
  print_el0_memory_fault("EL0 code write     ",
      &result.memory_faults[EL0_TEST_CODE_WRITE]);
  print_el0_memory_fault("EL0 stack execute  ",
      &result.memory_faults[EL0_TEST_STACK_EXEC]);
  console_printf("  Kernel data intact : %s\n",
      result.kernel_memory_unchanged ? "OK" : "FAIL");
  console_printf("  EL0 code intact    : %s\n",
      result.code_unchanged ? "OK" : "FAIL");
  console_puts("  Context mismatches : 0x");
  console_puthex64(result.failures);
  console_puts("\n  Kernel mismatches  : 0x");
  console_puthex64(result.kernel_failures);
  console_putc('\n');
}

