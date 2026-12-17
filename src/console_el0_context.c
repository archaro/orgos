#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "el0_context_diag.h"
#include "syscall.h"

static const char *state_name(el0_context_state_t state) {
  switch (state) {
    case EL0_CONTEXT_EMPTY: return "EMPTY";
    case EL0_CONTEXT_READY: return "READY";
    case EL0_CONTEXT_RUNNING: return "RUNNING";
    case EL0_CONTEXT_YIELDED: return "YIELDED";
    case EL0_CONTEXT_EXITED: return "EXITED";
    case EL0_CONTEXT_FAULTED: return "FAULTED";
    case EL0_CONTEXT_SYSCALL: return "SYSCALL";
    case EL0_CONTEXT_INTERRUPTED: return "INTERRUPTED";
    default: return "INVALID";
  }
}

static void fault_register(const char *name, uint64_t value) {
  console_printf("  %s: 0x", name);
  console_puthex64(value);
  console_putc('\n');
}

static void show_fault(unsigned int id, const el0_context_diag_info_t *info) {
  el0_context_fault_t fault;
  if (!el0_context_get_fault(id, &fault))
    return;
  console_printf("  Fault owner        : %u\n", fault.context_id);
  fault_register("Fault EC           ", (fault.frame.esr >> 26) & 0x3fU);
  fault_register("Fault PC           ", fault.frame.elr);
  fault_register("Fault SP           ", fault.frame.sp);
  fault_register("ESR_EL1            ", fault.frame.esr);
  fault_register("SPSR_EL1           ", fault.frame.spsr);
  if (fault.far_valid)
    fault_register("FAR_EL1            ", fault.frame.far);
  else
    console_puts("  FAR_EL1            : unavailable for this exception\n");
  if (info->own_alias_test)
    console_printf("EL0 physical-alias test: %s\n",
        info->fault_test_passed ? "PASS" : "FAIL");
  if (info->cross_stack_test)
    console_printf("EL0 cross-stack protection test: %s\n",
        info->fault_test_passed ? "PASS" : "FAIL");
  if (info->fault_test)
    console_printf("EL0 fault containment test: %s\n",
        info->fault_test_passed ? "PASS" : "FAIL");
  console_puts("EL0 context terminated; reset required.\n");
}

static void show_context(unsigned int id) {
  el0_context_diag_info_t info;
  el0_context_diag_get_info(id, &info);
  const el0_context_info_t *execution = &info.execution;
  console_printf("EL0 context %u: %s\n", id, state_name(execution->state));
  if (execution->state == EL0_CONTEXT_EMPTY)
    return;
  console_printf("  Instance           : %llu\n",
      (unsigned long long)execution->instance);
  console_printf("  Instance lifetime  : %s\n",
      execution->lifetime == EL0_INSTANCE_LIVE ? "LIVE" : "TERMINATED");
  const char *reclamation = execution->reclamation == INSTANCE_RECLAIM_NONE ?
      "not requested" : execution->reclamation == INSTANCE_RECLAIM_COMPLETE ?
      "COMPLETE" : execution->reclamation == INSTANCE_RECLAIM_PENDING ?
      "PENDING" : "BLOCKED";
  console_printf("  Reclamation        : %s\n", reclamation);
  if (execution->termination == EL0_TERMINATION_TRUSTED)
    console_puts("  Termination        : trusted cancellation\n");
  if (execution->termination == EL0_TERMINATION_EXECUTION_TIMEOUT) {
    el0_context_timeout_t timeout;
    console_puts("  Termination        : EXECUTION TIMEOUT\n");
    if (el0_context_get_timeout(id, &timeout)) {
      fault_register("Interrupted PC     ", timeout.interrupted.elr);
      fault_register("Interrupted PSTATE ", timeout.interrupted.spsr);
      fault_register("Interrupted SP     ", timeout.interrupted.sp_el0);
      console_printf("  Timeout entry      : %llu\n",
          (unsigned long long)timeout.execution.entry);
      console_printf("  Start/deadline/IRQ/return ticks: %llu/%llu/%llu/%llu\n",
          (unsigned long long)timeout.execution.started,
          (unsigned long long)timeout.execution.deadline,
          (unsigned long long)timeout.execution.irq_at,
          (unsigned long long)timeout.continued_at);
    }
  }
  console_printf("  Workload           : %s\n",
      execution->workload == EL0_WORKLOAD_APPLICATION ? "APPLICATION" :
      execution->workload == EL0_WORKLOAD_DIAGNOSTIC ? "DIAGNOSTIC" :
      "INVALID");
  fault_register("Private data PA    ", execution->physical_data);
  fault_register("Address-space root ", execution->address_space_root);
  fault_register("Virtual stack base ", execution->virtual_stack);
  fault_register("Physical backing   ", execution->physical_stack);
  if (execution->stack_mapping.checked) {
    const el0_stack_probe_t *mapping = &execution->stack_mapping;
    fault_register("EL0 read -> PA     ", mapping->read_physical);
    fault_register("EL0 write -> PA    ", mapping->write_physical);
    console_printf("  Stack mapping      : %s\n",
        mapping->valid ? "OK (RW/XN; aliases denied)" : "FAIL");
  } else {
    console_puts("  Stack mapping      : Not probed\n");
  }
  if (execution->resumptions) {
    fault_register("Entry TTBR0        ", execution->entered_root);
    fault_register("Trap TTBR0         ", execution->trapped_root);
    fault_register("Kernel TTBR0       ", execution->restored_root);
    console_printf("  Address switching  : %s\n",
        execution->address_space_ok ? "OK" : "FAIL");
  }
  console_printf("  Resumptions        : %llu\n",
      (unsigned long long)execution->resumptions);
  console_printf("  Yields             : %llu\n",
      (unsigned long long)execution->yields);
  if (execution->completion_reason == EL0_COMPLETION_APPLICATION_EXIT) {
    console_printf("  Application exit   : %d\n", (int)execution->exit_status);
  } else {
    if (execution->completion_reason == EL0_COMPLETION_DIAGNOSTIC)
      console_puts("  Completion         : diagnostic exit\n");
    console_printf(execution->state == EL0_CONTEXT_FAULTED ?
        "  Last yield result  : %llu\n" : "  Last return value  : %llu\n",
        (unsigned long long)execution->result);
  }
  console_puts("  Kernel mismatches  : 0x");
  console_puthex64(execution->kernel_failures);
  console_putc('\n');
  if (!info.applicable) {
    console_puts("  Calculation diagnostic: not applicable\n");
    if (execution->state == EL0_CONTEXT_FAULTED)
      show_fault(id, &info);
    return;
  }
  if (execution->state != EL0_CONTEXT_FAULTED)
    console_printf("  Stack contents     : %s\n",
        info.stack_ok ? "OK" : "FAIL");
  console_puts("  Context mismatches : 0x");
  console_puthex64(info.context_failures);
  console_putc('\n');
  if (execution->state == EL0_CONTEXT_FAULTED) {
    show_fault(id, &info);
    return;
  }
  if (info.fault_test && execution->state == EL0_CONTEXT_EXITED) {
    console_puts("EL0 fault containment test: FAIL "
        "(expected fault missing)\n");
    return;
  }
  if (execution->state == EL0_CONTEXT_EXITED || info.context_failures ||
      execution->kernel_failures || !info.stack_ok)
    console_printf("EL0 cooperative test: %s\n",
        info.passed ? "PASS" : "FAIL");
}

// Mutations require an explicit ID; status without one reports both slots.
static bool parse_id(const char **args, unsigned int *id) {
  if (!console_arg_uint(args, id) || *id >= EL0_CONTEXT_COUNT) {
    console_puts("Invalid EL0 context ID; use 0 or 1.\n");
    return false;
  }
  return true;
}

void cmd_el0ctx(const char *args) {
  if (console_arg_word(&args, "application")) {
    unsigned int id;
    if (!console_arg_word(&args, "start") || !parse_id(&args, &id) ||
        !console_arg_end(args))
      goto usage;
    if (!el0_context_start_application(id)) {
      console_puts("Cannot start application: slot busy or image invalid.\n");
      return;
    }
    show_context(id);
    return;
  }
  if (console_arg_end(args) || console_arg_word(&args, "status")) {
    if (console_arg_end(args)) {
      for (unsigned int id = 0; id < EL0_CONTEXT_COUNT; id++)
        show_context(id);
    } else {
      unsigned int id;
      if (!parse_id(&args, &id))
        return;
      if (!console_arg_end(args))
        goto usage;
      show_context(id);
    }
    return;
  }
  if (console_arg_word(&args, "start")) {
    unsigned int id;
    if (!parse_id(&args, &id))
      return;
    bool alias = console_arg_word(&args, "alias");
    bool cross = !alias && console_arg_word(&args, "cross");
    bool fault = !alias && !cross && console_arg_word(&args, "fault");
    if (!console_arg_end(args))
      goto usage;
    el0_context_diag_variant_t variant = alias ? EL0_CONTEXT_DIAG_ALIAS :
        cross ? EL0_CONTEXT_DIAG_CROSS :
        fault ? EL0_CONTEXT_DIAG_FAULT : EL0_CONTEXT_DIAG_NORMAL;
    bool started = el0_context_diag_start(id, variant);
    if (!started) {
      console_puts("Cannot start EL0 context: "
          "stack busy or mappings invalid.\n");
      return;
    }
    show_context(id);
    return;
  }
  bool resume = console_arg_word(&args, "resume");
  if (resume || console_arg_word(&args, "reset")) {
    unsigned int id;
    if (!parse_id(&args, &id))
      return;
    if (!console_arg_end(args))
      goto usage;
    if (resume) {
      el0_context_info_t info;
      bool resumed = el0_context_get_info(id, &info) &&
          (info.workload == EL0_WORKLOAD_APPLICATION ? syscall_resume(id) :
           el0_context_diag_resume(id));
      if (!resumed) {
        console_puts("Cannot resume EL0 context: "
            "not ready or context checks failed.\n");
        return;
      }
      show_context(id);
    } else {
      if (!el0_context_reset(id)) {
        console_puts("Cannot reset: transition, claim or unreclaimed resources.\n");
        return;
      }
      console_printf("EL0 context %u: EMPTY\n", id);
    }
    return;
  }
usage:
  console_puts("Usage: el0ctx [start <0|1> [fault|cross|alias] | "
      "resume <0|1> | status [0|1] | reset <0|1> | "
      "application start <0|1>]\n");
}
