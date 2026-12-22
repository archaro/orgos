#include "console.h"
#include "console_args.h"
#include "console_commands.h"
#include "el0_context.h"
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

// Temporary bootstrap/recovery only. No diagnostic workload admission.
void cmd_el0ctx(const char *args) {
  bool application = console_arg_word(&args, "application");
  bool start = application && console_arg_word(&args, "start");
  bool resume = !application && console_arg_word(&args, "resume");
  bool reset = !application && !resume && console_arg_word(&args, "reset");
  unsigned int id;
  if ((!start && !resume && !reset) || !console_arg_uint(&args, &id) ||
      id >= EL0_CONTEXT_COUNT || !console_arg_end(args)) {
    console_puts("Recovery: el0ctx application start <0|1> | "
        "resume <0|1> | reset <0|1>\n");
    return;
  }
  el0_context_info_t info;
  bool ok = start ? el0_context_start_application(id) :
      reset ? el0_context_reset(id) :
      el0_context_get_info(id, &info) &&
      info.workload == EL0_WORKLOAD_APPLICATION && syscall_resume(id);
  if (!ok) {
    console_puts("Recovery operation refused: state, ownership or cleanup.\n");
    return;
  }
  if (el0_context_get_info(id, &info))
    console_printf("Context %u: %s instance %llu lifetime %u "
        "reclamation %u termination %u exit %d mismatches %016llx\n",
        id, state_name(info.state),
        (unsigned long long)info.instance, (unsigned int)info.lifetime,
        (unsigned int)info.reclamation, (unsigned int)info.termination,
        (int)info.exit_status, (unsigned long long)info.kernel_failures);
}
