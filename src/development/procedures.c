#include "development.h"
#include "development_selection.h"
#include "development_procedures.h"
#include "console_output.h"
#include "terminal.h"
#include "el0_context.h"
#include "el0_context_diag.h"
#include "el0_diag_support.h"
#include "timer.h"
#include "usb.h"
#include "usb_enumerate.h"
#include "usb_dma_diag.h"
#include "usb_midi_test.h"
#include "usb_midi_rx.h"
#include "midi_auto.h"
#include "midi_output.h"
#include "midi_input.h"
#include "xhci.h"
#include "xhci_transfer.h"
#include "xhci_dma_diag.h"
#include "foreground_timing.h"
#include "console_session.h"
#include "execution_watchdog_diag.h"
#include "execution_preemption_diag.h"

// One selected fixed procedure, one boot, no dynamic dispatch or arguments.
static enum { INITIAL, DISCOVERY, EXECUTING, RETIRING, FINISHED } phase;
static usb_device_t target;
static uint64_t began, retirement_began;
static unsigned int noops;
static bool prepared;
bool development_scheduler_enabled(void) {
  return DEVELOPMENT_PROCEDURE == DEV_NONE || APPLICATION_BOOT_CONSOLE;
}

static void finish(const char *result) {
  console_printf("Development %s: %s\n", DEVELOPMENT_NAME, result);
  phase = FINISHED;
}
static void verdict(const char *name, bool passed) {
  console_printf("%s: %s\n", name, passed ? "PASS" : "FAIL");
}
bool development_msi_boot_enabled(void) {
  return DEVELOPMENT_PROCEDURE != DEV_MSI_SOFTWARE &&
      DEVELOPMENT_PROCEDURE != DEV_MSI_PHYSICAL;
}
process_result_t development_console_create(unsigned int slot,
    const application_t *application,
    process_ref_t *created) {
  if (DEVELOPMENT_PROCEDURE == DEV_CONSOLE_FAULT)
    return el0_context_create_console_fault_fixture(slot,application,created);
  if (DEVELOPMENT_PROCEDURE == DEV_CONSOLE_WATCHDOG)
    return el0_context_create_watchdog_fixture(slot,application,created);
  if (DEVELOPMENT_PROCEDURE == DEV_CONSOLE_COMPLETION)
    return el0_context_create_console_completion_fixture(slot,application,created);
  return el0_context_create_application(slot,application,created);
}
static bool supervisor_probe(void) {
  if (DEVELOPMENT_PROCEDURE != DEV_CONSOLE_FAULT &&
      DEVELOPMENT_PROCEDURE != DEV_CONSOLE_WATCHDOG &&
      DEVELOPMENT_PROCEDURE != DEV_CONSOLE_COMPLETION) return false;
  console_supervisor_status_t status;
  console_session_status(&status);
  if (status.phase != CONSOLE_PHASE_DEGRADED) return true;
  console_supervisor_previous_t previous = {0};
  bool retained = console_session_previous(&previous);
  bool completion = DEVELOPMENT_PROCEDURE == DEV_CONSOLE_COMPLETION;
  bool passed = retained && status.attempts == 3 &&
      status.replacements == 2 && status.terminations == 3 &&
      status.context == previous.context && status.instance == previous.instance &&
      previous.instance && previous.launch_result == CONSOLE_SESSION_STARTED &&
      previous.required_grants &&
      previous.assigned_grants == previous.required_grants &&
      !previous.kernel_failures &&
      status.degraded == (completion ? CONSOLE_DEGRADED_SHORT_LOOP :
          CONSOLE_DEGRADED_UNEXPECTED_LIMIT) &&
      status.unexpected_total == (completion ? 0U : 3U);
  if (retained) {
    console_printf("Supervisor cutoff: attempts %llu outcome %llu status %d "
        "unexpected %llu short %llu; retained instance %llu\n",
        (unsigned long long)status.attempts,
        (unsigned long long)previous.outcome, (int)previous.exit_status,
        (unsigned long long)status.unexpected_total,
        (unsigned long long)status.short_chain,
        (unsigned long long)previous.instance);
    el0_context_fault_t f;
    bool fault = console_session_fault(previous.instance,&f);
    if (fault) {
      console_printf("Retained sync fault PC %016llx ESR %016llx PSTATE %016llx\n",
          (unsigned long long)f.frame.elr, (unsigned long long)f.frame.esr,
          (unsigned long long)f.frame.spsr);
      console_printf("Captured fault owner/instance/entry/final: %u/%llu/%llu/%u\n",
          f.evidence.owner,(unsigned long long)f.evidence.process.instance,
          (unsigned long long)f.evidence.entry,f.evidence.finalized);
    }
    el0_context_timeout_t t;
    bool timeout = console_session_timeout(previous.instance,&t);
    if (timeout) {
      console_printf("Retained watchdog PC %016llx entry %llu deadline/IRQ %llu/%llu\n",
          (unsigned long long)t.interrupted.elr,
          (unsigned long long)t.execution.entry,
          (unsigned long long)t.execution.fatal_deadline,
          (unsigned long long)t.execution.irq_at);
      console_printf("Captured timeout owner/instance/entry/final: %u/%llu/%llu/%u\n",
          t.evidence.owner,(unsigned long long)t.evidence.process.instance,
          (unsigned long long)t.evidence.entry,t.evidence.finalized);
    }
    if (completion) {
      passed &= status.short_chain == 3 && !fault && !timeout &&
          previous.outcome == CONSOLE_OUTCOME_COMPLETED && previous.exit_valid &&
          !previous.exit_status && previous.termination == EL0_TERMINATION_EXIT &&
          previous.completion == EL0_COMPLETION_APPLICATION_EXIT;
    } else {
      bool watchdog = DEVELOPMENT_PROCEDURE == DEV_CONSOLE_WATCHDOG;
      const execution_evidence_t *e = watchdog ? &t.evidence : &f.evidence;
      passed &= !previous.exit_valid &&
          previous.outcome == (watchdog ? CONSOLE_OUTCOME_WATCHDOG :
              CONSOLE_OUTCOME_FAULT) &&
          previous.termination == (watchdog ? EL0_TERMINATION_EXECUTION_TIMEOUT :
              EL0_TERMINATION_FAULT) &&
          (watchdog ? timeout && !fault : fault && !timeout);
      if (watchdog ? timeout : fault) {
        passed &= e->captured && e->finalized && e->continuation_valid &&
            e->owner == EXECUTION_OWNER_PROCESS && e->entry &&
            e->process.slot == previous.context &&
            e->process.instance == previous.instance;
        if (watchdog)
          passed &= t.execution.instance == previous.instance &&
              t.execution.entry == e->entry &&
              t.execution.entry>2 && t.execution.policy==EXECUTION_SUPERVISED &&
              t.execution.reason==EXECUTION_FATAL &&
              t.execution.fatal_deadline<=t.execution.ended_at &&
              t.execution.deadline <= t.execution.irq_at &&
              t.execution.irq_at <= t.continued_at;
      }
    }
  }
  verdict("Console recovery cutoff/evidence", passed);
  finish("FINISHED; inspect retained supervisor evidence");
  return true;
}
void development_prepare(void) {
  if (DEVELOPMENT_PROCEDURE == DEV_NONE) return;
  console_printf("Trusted development procedure: %s\n", DEVELOPMENT_NAME);
  if (!el0_context_foreground_quiescent() ||
      terminal_get_info().state != TERMINAL_KERNEL) {
    finish("REFUSED before setup: execution/terminal ownership"); return;
  }
  prepared = true;
  if (DEVELOPMENT_PROCEDURE==DEV_CONSOLE_PEERS) development_console_peers_prepare();
  if (DEVELOPMENT_PROCEDURE==DEV_PREEMPTION) development_preemption_prepare();
  if (DEVELOPMENT_PROCEDURE==DEV_TIMED_SLEEP) development_sleep_prepare();
  began = timer_now_us();
  // Reserve physical test endpoints from their first enumeration. This is
  // explicit trusted boot policy, never a forced takeover of existing I/O.
  if (DEVELOPMENT_PHYSICAL) midi_auto_set_enabled(false);
}
static bool discover(void) {
  unsigned int found = 0;
  usb_device_t candidate;
  for (unsigned int i = 0; i < USB_MANAGED_DEVICE_CAPACITY; i++) {
    if (!usb_get_device_at(i, &candidate) ||
        candidate.state != USB_DEVICE_ACTIVE ||
        candidate.parent_port != DEVELOPMENT_PORT) continue;
    target = candidate; found++;
  }
  if (found > 1) { finish("REFUSED: ambiguous target"); return false; }
  return found == 1;
}
static bool target_live(void) {
  usb_device_t generation, slot, connection;
  usb_enum_info_t enumeration;
  return target.generation && target.slot_id &&
      usb_get_device_by_generation(target.generation, &generation) &&
      generation.state == USB_DEVICE_ACTIVE &&
      generation.slot_id == target.slot_id &&
      generation.root_port == target.root_port &&
      generation.parent_slot == target.parent_slot &&
      generation.parent_port == target.parent_port &&
      usb_get_device_by_slot(target.slot_id, &slot) &&
      slot.generation == target.generation &&
      usb_get_device_by_connection(target.root_port, target.parent_slot,
          target.parent_port, &connection) &&
      connection.generation == target.generation &&
      connection.slot_id == target.slot_id &&
      usb_get_enumeration_generation(target.generation, &enumeration) &&
      enumeration.result == USB_ENUM_OK &&
      enumeration.slot_id == target.slot_id &&
      enumeration.hub_port == target.parent_port;
}
static bool exclusive(void) {
  midi_output_info_t output;
  return !usb_midi_rx_owns_generation(target.generation) &&
      (!midi_output_get_info(target.generation, &output) ||
       output.state == MIDI_OUTPUT_IDLE);
}
static void retire(void) {
  usb_lifecycle_run_info_t existing;
  if (usb_lifecycle_get_run_info_generation(target.generation, &existing) &&
      existing.generation == target.generation &&
      existing.slot_id == target.slot_id &&
      (existing.state == USB_LIFECYCLE_RUN_ARMED ||
       existing.state == USB_LIFECYCLE_RUN_COMPLETE)) {
    retirement_began = timer_now_us();
    phase = RETIRING;
    return; // Observe the already-owned lifecycle; never overwrite it.
  }
  bool exact = DEVELOPMENT_PROCEDURE == DEV_EXACT_DMA_IN ||
      DEVELOPMENT_PROCEDURE == DEV_EXACT_DMA_OUT;
  bool admitted = exact ? usb_dma_diag_retire(target.generation) :
      exclusive() && usb_lifecycle_arm_generation(target.generation) &&
      usb_device_quiesce_development(target.generation, target.slot_id);
  if (!admitted) {
    finish("RETIREMENT BLOCKED; retain ownership/evidence, no reuse"); return;
  }
  retirement_began = timer_now_us();
  phase = RETIRING;
  console_puts("Retirement armed; normal foreground lifecycle owns cleanup.\n");
}
static void stress_status(void) {
  usb_midi_in_stress_info_t info;
  if (!usb_midi_in_stress_get_info(&info)) {
    console_puts("Stress observation UNAVAILABLE\n"); return;
  }
  const char *state = info.state == USB_MIDI_IN_STRESS_PASS ? "PASS" :
      info.state == USB_MIDI_IN_STRESS_INCONCLUSIVE ? "INCONCLUSIVE" :
      info.state == USB_MIDI_IN_STRESS_FAILED ? "FAIL" : "RUNNING";
  console_printf("Raw IN stress: %s; packets %u/600 transfers %u wraps %u "
      "error %u fault transfer/packet %u/%u discarded %llu\n", state,
      info.packets, info.transfers, info.wraps, (unsigned int)info.error,
      info.fault_transfer, info.fault_packet,
      (unsigned long long)info.discarded_transfers);
  console_printf("  Expected/actual TRB %016llx/%016llx elapsed %llu us\n",
      (unsigned long long)info.expected_trb,
      (unsigned long long)info.actual_trb, (unsigned long long)info.elapsed_us);
}
static void physical_start(void) {
  if (!target_live() || !exclusive()) {
    finish("REFUSED: target or production endpoint ownership"); return;
  }
  xhci_bulk_in_stream_stats_t input;
  xhci_bulk_out_async_info_t output;
  if ((xhci_bulk_in_stream_get_stats(target.slot_id, &input) && input.started) ||
      (xhci_bulk_out_async_get(target.slot_id, &output) &&
       output.state != XHCI_BULK_OUT_ASYNC_IDLE)) {
    finish("REFUSED: raw endpoint already owned"); return;
  }
  console_printf("Pinned port %u generation %u slot %u\n",
      DEVELOPMENT_PORT, target.generation, (unsigned int)target.slot_id);
  began = timer_now_us();
  phase = EXECUTING;
  switch (DEVELOPMENT_PROCEDURE) {
    case DEV_MIDI_OUT:
      development_midiout(target.generation, DEVELOPMENT_CABLE); retire(); break;
    case DEV_MIDI_WRAP:
      development_midiwrap(target.generation, DEVELOPMENT_CABLE); retire(); break;
    case DEV_RAW_OUT: {
      usb_enum_info_t enumeration;
      uint8_t packet[4]; const uint8_t message[] = {0xbf,0x66,0x20};
      if (!usb_get_enumeration_generation(target.generation, &enumeration) ||
          !usb_midi_out_packet(&enumeration.midi, DEVELOPMENT_CABLE,
              0x0b, message, packet)) {
        finish("REFUSED: OUT cable unavailable"); return;
      }
      xhci_bulk_out_result_t result =
          xhci_bulk_out_async_start(target.slot_id, packet, sizeof(packet));
      console_printf("Raw OUT submission result %u\n", (unsigned int)result);
      if (result != XHCI_BULK_OUT_OK) retire();
      break;
    }
    case DEV_RAW_IN: {
      xhci_bulk_in_arm_result_t result =
          xhci_bulk_in_stream_start(target.slot_id);
      console_printf("Raw IN arm result %u; send one USB-MIDI transfer.\n",
          (unsigned int)result);
      if (result != XHCI_BULK_IN_ARM_OK) retire();
      break;
    }
    case DEV_MIDI_IN_STRESS:
      if (!usb_midi_in_stress_start_generation(target.generation)) {
        finish("REFUSED: stress receiver admission"); return;
      }
      console_puts("Raw IN stress ARMED; send 600 BF 66 VV packets slowly.\n");
      break;
    case DEV_EXACT_DMA_IN:
    case DEV_EXACT_DMA_OUT: {
      const uint8_t packet[] = {0x0b,0xbf,0x66,0x20};
      bool input = DEVELOPMENT_PROCEDURE == DEV_EXACT_DMA_IN;
      if (!usb_dma_diag_start(target.generation, DEVELOPMENT_PA,
          input, packet, sizeof(packet))) {
        finish("REFUSED: exact allocation or exclusive DMA admission"); return;
      }
      development_dma_status();
      if (input)
        console_puts("Exact IN ARMED; send one four-byte USB-MIDI packet.\n");
      break;
    }
    default: finish("REFUSED: incompatible physical selection"); break;
  }
}
static void physical_progress(void) {
  // After pinning, never discover a replacement even on the same port.
  if (!target_live()) {
    console_puts("Target incarnation changed; pending ownership retained.\n");
    retire(); return;
  }
  bool expired = timer_now_us() - began >= DEVELOPMENT_DURATION_US;
  if (DEVELOPMENT_PROCEDURE == DEV_RAW_OUT) {
    xhci_bulk_out_async_info_t info;
    if (xhci_bulk_out_async_get(target.slot_id, &info) &&
        info.state != XHCI_BULK_OUT_ASYNC_PENDING) {
      console_printf("Raw OUT state %u result %u completion %u TRB %016llx\n",
          (unsigned int)info.state, (unsigned int)info.result,
          (unsigned int)info.transfer.completion_code,
          (unsigned long long)info.transfer.transfer_trb);
      bool reaped = xhci_bulk_out_async_reap(target.slot_id, &info);
      console_printf("Raw OUT reap: %s; uncertainty still requires lifecycle.\n",
          reaped ? "acknowledged" : "retained");
      retire(); return;
    }
  } else if (DEVELOPMENT_PROCEDURE == DEV_RAW_IN) {
    xhci_bulk_in_info_t info;
    if (xhci_bulk_in_stream_read(target.slot_id, &info)) {
      if (info.received > sizeof(info.data)) {
        console_puts("Raw IN FAIL: invalid received extent.\n");
        retire(); return;
      }
      console_printf("Raw IN slot %u bytes %u completion %u TRB %016llx\n",
          (unsigned int)info.slot_id, info.received,
          (unsigned int)info.completion_code,
          (unsigned long long)info.transfer_trb);
      verdict("Raw IN completion ownership", info.slot_id == target.slot_id);
      for (uint32_t i = 0; i < info.received; i++)
        console_printf("%02x%s", (unsigned int)info.data[i],
            (i+1)%16 ? " " : "\n");
      console_putc('\n'); retire(); return;
    }
  } else if (DEVELOPMENT_PROCEDURE == DEV_MIDI_IN_STRESS) {
    usb_midi_in_stress_info_t info;
    if (usb_midi_in_stress_get_info(&info) &&
        info.state != USB_MIDI_IN_STRESS_RUNNING) {
      stress_status(); retire(); return;
    }
  } else {
    xhci_dma_diag_info_t info;
    if (xhci_dma_diag_get(&info) && info.state != XHCI_DMA_DIAG_PENDING) {
      development_dma_status(); retire(); return;
    }
  }
  if (expired) {
    console_puts("Observation deadline: INCONCLUSIVE; "
        "timeout is not DMA quiescence.\n");
    if (DEVELOPMENT_PROCEDURE == DEV_MIDI_IN_STRESS) stress_status();
    if (DEVELOPMENT_PROCEDURE == DEV_EXACT_DMA_IN ||
        DEVELOPMENT_PROCEDURE == DEV_EXACT_DMA_OUT) development_dma_status();
    retire();
  }
}
static void profile(void) {
  if (phase == INITIAL) {
    if (terminal_get_info().state != TERMINAL_APPLICATION) return;
    foreground_timing_start(); began = timer_now_us(); phase = EXECUTING;
    return;
  }
  if (phase != EXECUTING || timer_now_us() - began < DEVELOPMENT_DURATION_US)
    return;
  foreground_timing_stop();
  // Do not interleave trusted diagnostic output with application UART output.
  if (terminal_get_info().state != TERMINAL_KERNEL) return;
  static const char *const names[] = {"USB/MIDI","reclamation","control",
    "console supervision","application scheduling","idle delay","resume/trap","syscall dispatch",
    "full MMU audit","process creation","process destruction",
    "process root selection","stack/peer probes","service claim admission"};
  _Static_assert(sizeof(names)/sizeof(names[0])==FOREGROUND_TIMING_COUNT,
      "Every measured foreground stage has a name");
  foreground_timing_info_t info; foreground_timing_read(&info);
  console_puts("Foreground timing frozen; nested rows overlap.\n");
  for (unsigned int i=0; i<FOREGROUND_TIMING_COUNT; i++) {
    foreground_timing_row_t *r = &info.rows[i];
    console_printf("  %s: calls %llu total %llu us max %llu us mean %llu us\n",
        names[i], (unsigned long long)r->calls, (unsigned long long)r->total_us,
        (unsigned long long)r->max_us,
        (unsigned long long)(r->calls ? r->total_us/r->calls : 0));
  }
  finish("FINISHED (timing observation)");
}
void development_step(void) {
  if (DEVELOPMENT_PROCEDURE == DEV_NONE || phase == FINISHED || !prepared)
    return;
  if (DEVELOPMENT_PROCEDURE == DEV_FOREGROUND_PROFILE) { profile(); return; }
  if (DEVELOPMENT_PROCEDURE == DEV_STAGED) {
    if (development_staged_step()) finish("FINISHED; inspect staged admission result");
    return;
  }
  if (DEVELOPMENT_PROCEDURE==DEV_CONSOLE_PEERS) {
    development_console_peers_step();return;
  }
  if (DEVELOPMENT_PROCEDURE==DEV_PREEMPTION) { development_preemption_step(); return; }
  if (DEVELOPMENT_PROCEDURE==DEV_TIMED_SLEEP) { development_preemption_step(); return; }
  if (supervisor_probe()) return;
  if (DEVELOPMENT_PROCEDURE == DEV_MULTIPROCESS) {
    if (development_multiprocess_step()) finish("FINISHED (mixed-image procedure)");
    return;
  }
  if (!el0_context_foreground_quiescent() ||
      terminal_get_info().state != TERMINAL_KERNEL) {
    finish("REFUSED: active execution, service claim or terminal ownership");
    return;
  }
  if (phase == RETIRING) {
    usb_lifecycle_run_info_t run;
    if (usb_lifecycle_get_run_info_generation(target.generation, &run)) {
      if (run.generation != target.generation ||
          run.slot_id != target.slot_id) {
        finish("RETIREMENT IDENTITY MISMATCH; retain ownership"); return;
      }
      if (run.state == USB_LIFECYCLE_RUN_COMPLETE) {
        if (DEVELOPMENT_PROCEDURE == DEV_EXACT_DMA_IN ||
            DEVELOPMENT_PROCEDURE == DEV_EXACT_DMA_OUT) development_dma_status();
        if (DEVELOPMENT_PROCEDURE == DEV_MIDI_IN_STRESS)
          console_printf("Stress bookkeeping reset after retirement: %s\n",
              usb_midi_in_stress_reset() ? "OK" : "retained");
        finish("FINISHED; lifecycle cleanup complete"); return;
      }
      if (run.state == USB_LIFECYCLE_RUN_FAILED) {
        finish("RETIREMENT FAILED; uncertain ownership retained"); return;
      }
    }
    if (timer_now_us()-retirement_began >= 30000000ULL)
      finish("RETIREMENT BLOCKED; pending ownership retained");
    return;
  }
  if (DEVELOPMENT_PHYSICAL) {
    if (phase == INITIAL) phase = DISCOVERY;
    if (phase == DISCOVERY) {
      if (discover()) physical_start();
      else if (phase != FINISHED && timer_now_us()-began >= 30000000ULL)
        finish("UNAVAILABLE: no unique enumerated target within 30 seconds");
    } else physical_progress();
    return;
  }
  // Existing procedures retain their own narrower admission requirements.
  switch (DEVELOPMENT_PROCEDURE) {
    case DEV_PROCESSES:
      development_processes();
      break;
    case DEV_SPACE_FACTORY:
      development_space_factory();
      break;
    case DEV_PAGE:
      development_page();
      break;
    case DEV_PAGE_RUN:
      development_page_run();
      break;
    case DEV_EL1_SVC:
      development_svc();
      break;
    case DEV_EL0_SERIAL:
      development_el0();
      break;
    case DEV_CONTEXTS:
      development_contexts(EL0_CONTEXT_DIAG_NORMAL);
      break;
    case DEV_CONTEXT_FAULT:
      development_contexts(EL0_CONTEXT_DIAG_FAULT);
      development_evidence_faults();
      break;
    case DEV_CONTEXT_CROSS:
      development_contexts(EL0_CONTEXT_DIAG_CROSS);
      break;
    case DEV_CONTEXT_ALIAS:
      development_contexts(EL0_CONTEXT_DIAG_ALIAS);
      break;
    case DEV_MAPPING:
      development_mapping();
      break;
    case DEV_USER_COPY:
      development_usermem();
      break;
    case DEV_SYSCALL:
      development_syscall();
      break;
    case DEV_IPC:
      development_ipc();
      break;
    case DEV_IPC_INTEGRATION:
      ipc_client_integration();
      break;
    case DEV_WATCHDOG:
      development_watchdog(DEVELOPMENT_CONTEXT);
      break;
    case DEV_PCIE_DMA:
      development_pcie_dma();
      break;
    case DEV_MSI_SOFTWARE:
      development_msi_software();
      break;
    case DEV_MSI_PHYSICAL:
      development_msi_physical();
      break;
    case DEV_DMA_OWNER:
      development_dma_owner();
      break;
    case DEV_DMA_CACHE:
      development_dma_cache();
      break;
    case DEV_DMA_EDGE:
      development_dma_edge();
      break;
    case DEV_DMA_COMPLETION:
      verdict("DMA completion classification", xhci_dma_diag_selftest());
      break;
    case DEV_EP0_MATCH:
      verdict("EP0 matching", xhci_ep0_match_selftest());
      break;
    case DEV_EP0_LATE:
      verdict("EP0 late completion", xhci_ep0_late_selftest());
      break;
    case DEV_EP0_RECOVERY:
      verdict("EP0 recovery", xhci_ep0_recovery_selftest());
      break;
    case DEV_OUT_STOP:
      verdict("OUT stop reconciliation", xhci_bulk_out_stop_selftest());
      break;
    case DEV_CANCELLATION:
      verdict("xHCI cancellation", xhci_cancellation_fault_selftest());
      verdict("USB lifecycle faults", usb_lifecycle_fault_selftest()); break;
    case DEV_ROUTE_FAULT:
      verdict("Completion routing", xhci_route_fault_selftest());
      break;
    case DEV_DISABLE_FAULT:
      verdict("Disable ownership", xhci_disable_fault_selftest());
      verdict("Lifecycle failure isolation",
          usb_lifecycle_disable_fault_selftest());
      break;
    case DEV_MIDI_BACKPRESSURE:
      verdict("MIDI backpressure", midi_input_backpressure_selftest());
      break;
    case DEV_NOOPS: {
      xhci_noop_info_t info;
      if (xhci_noop(&info) != XHCI_NOOP_OK) {
        finish("FAIL: command completion"); return;
      }
      noops++;
      if (noops%100 == 0) console_printf("Completed %u/600 commands.\n", noops);
      if (noops < 600) return;
      verdict("600 sequential commands", true); break;
    }
    default: finish("REFUSED: invalid procedure"); return;
  }
  // FINISHED is execution completion, never an aggregate PASS verdict.
  finish("FINISHED; inspect procedure-specific outcomes above");
}
