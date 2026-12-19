#include "usb_request_commands.h"
#include "presentation.h"
#include "args.h"
#include <orgos/usb.h>

static console_command_result_t unavailable(console_command_output_t out,
    orgos_observation_call_t call, uint32_t result) {
  const char *why = call.bad_reply ? "malformed reply" :
      call.status == SYSCALL_EACCES ? "request rights denied" :
      call.status ? "transport/service error; accepted work is not rolled back" :
      result == OBS_LOST ? "completion evidence displaced" :
      result == OBS_FUTURE ? "request identity not allocated" :
      result == OBS_ABSENT ? "no retained request" : "unavailable";
  return message(out, why) == COMMAND_OUTPUT_ERROR ? COMMAND_OUTPUT_ERROR :
      message(out, "\r\n");
}
static const char *state_name(uint64_t state) {
  static const char *const names[] = {"NONE", "QUEUED", "RUNNING", "COMPLETE",
    "FAILED", "STALE", "CANCELLED"};
  return state < 7 ? names[state] : "invalid";
}
static const char *outcome_name(uint64_t outcome) {
  static const char *const names[] = {"pending", "success", "recorded attempt; no new attempt",
    "admission not ready", "recovery ineligible", "submission-gate closure failed",
    "gate closed; lifecycle NOT armed", "lifecycle armed; recovery still continuing",
    "refresh failed", "target changed", "requester authority lost", "USB unavailable",
    "enumeration failed; ownership may remain"};
  return outcome < 13 ? names[outcome] : "invalid";
}
static console_command_result_t show(console_command_output_t out,
    const orgos_usb_request_info_result_t *r) {
  if (r->call.status || r->result != OBS_PRESENT)
    return unavailable(out, r->call, r->result);
  const orgos_usb_request_info_t *i = &r->info;
  if (!formatted(out, "USB request %llu port %llu op %llu: %s; %s\r\n"
      "  Requester context %llu instance %llu; expected epoch %llu record %llu/%llu generation %llu\r\n"
      "  Result %llu detail %llu progress 0x%llx; owner entered %s; acknowledged %s\r\n"
      "  Result record %llu/%llu generation %llu; queued/start/finish us %llu/%llu/%llu\r\n"
      "  Replacements %llu; unacknowledged displacements %llu\r\n",
      (unsigned long long)i->id, (unsigned long long)i->port,
      (unsigned long long)i->operation, state_name(i->state), outcome_name(i->outcome),
      (unsigned long long)i->requester_context, (unsigned long long)i->requester_instance,
      (unsigned long long)i->expected_epoch, (unsigned long long)i->expected_index,
      (unsigned long long)i->expected_incarnation, (unsigned long long)i->expected_generation,
      (unsigned long long)i->subsystem_result, (unsigned long long)i->detail,
      (unsigned long long)i->progress, i->owner_entered ? "Yes" : "No",
      i->acknowledged ? "Yes" : "No", (unsigned long long)i->observed_index,
      (unsigned long long)i->observed_incarnation, (unsigned long long)i->observed_generation,
      (unsigned long long)i->queued_us, (unsigned long long)i->started_us,
      (unsigned long long)i->finished_us, (unsigned long long)i->replacements,
      (unsigned long long)i->unacknowledged_displacements)) return COMMAND_OUTPUT_ERROR;
  if ((i->progress & IPC_USB_REQUEST_OBSERVATION_VALID) && !formatted(out,
      "  Fresh hardware read at %llu us: status 0x%04llx change 0x%04llx; owner code %llu\r\n"
      "  Retained notification %llu status 0x%04llx change 0x%04llx\r\n",
      (unsigned long long)i->observation_us, (unsigned long long)i->status,
      (unsigned long long)i->change, (unsigned long long)i->connection_owner,
      (unsigned long long)i->notification_sequence, (unsigned long long)i->notification_status,
      (unsigned long long)i->notification_change)) return COMMAND_OUTPUT_ERROR;
  return COMMAND_CONTINUE;
}
static console_command_result_t submit(console_command_output_t out,
    uint32_t operation, uint32_t port, uint32_t generation) {
  orgos_usb_request_target_result_t target = orgos_usb_get_request_target(port);
  if (target.call.status || target.result != OBS_PRESENT)
    return unavailable(out, target.call, target.result);
  if (generation && target.info.generation != generation)
    return message(out, "Target generation changed; rediscover before submitting.\r\n");
  orgos_usb_request_submit_result_t r;
  switch (operation) {
    case IPC_USB_REQUEST_ENUMERATION: r=orgos_usb_request_enumeration(&target.info); break;
    case IPC_USB_REQUEST_RECOVERY: r=orgos_usb_request_recovery(&target.info); break;
    case IPC_USB_REQUEST_HUB: r=orgos_usb_request_hub_refresh(&target.info); break;
    default: r=orgos_usb_request_lifecycle_refresh(&target.info); break;
  }
  if (r.call.status || r.result != OBS_PRESENT)
    return unavailable(out, r.call, r.result);
  if (r.admission != IPC_USB_REQUEST_ACCEPTED)
    return formatted(out, "USB request not accepted: admission %u reason %u (port %u).\r\n",
        r.admission, r.reason, r.port) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  return formatted(out, "USB request %llu accepted for port %u; hardware success is not implied.\r\n"
      "  Inspect: usb request status %u %llu\r\n",
      (unsigned long long)r.id, r.port, r.port, (unsigned long long)r.id) ?
      COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}
static console_command_result_t generation_request(const char *args,
    console_command_output_t out, uint32_t operation) {
  uint32_t generation;
  if (!console_arg_u32(&args, &generation) || !generation || !console_arg_end(args))
    return message(out, "A complete nonzero generation is required.\r\n");
  for (uint32_t port = 1; port <= 4; port++) {
    orgos_usb_request_target_result_t target = orgos_usb_get_request_target(port);
    if (target.call.status) return unavailable(out, target.call, target.result);
    if (target.result == OBS_PRESENT && target.info.generation == generation)
      return submit(out, operation, port, generation);
    if (target.result != OBS_PRESENT && target.result != OBS_UNAVAILABLE)
      return unavailable(out, target.call, target.result);
  }
  return message(out, "Generation is stale or absent.\r\n");
}
console_command_result_t console_usb_hardware(const char *args,
    console_command_output_t out, bool *handled) {
  *handled = true;
  const char *original = args;
  if (console_arg_word(&args, "enumerate")) {
    uint32_t port;
    if (!console_arg_word(&args, "port") || !console_arg_u32(&args, &port) ||
        !port || port > 4 || !console_arg_end(args))
      return message(out, "Usage: usb enumerate port <1-4>\r\n");
    return submit(out, IPC_USB_REQUEST_ENUMERATION, port, 0);
  }
  args = original;
  if (console_arg_word(&args, "hubports")) {
    if (console_arg_end(args)) {
      if (!text(out, "Four independent refresh requests; no atomic hardware snapshot.\r\n"))
        return COMMAND_OUTPUT_ERROR;
      for (uint32_t port = 1; port <= 4; port++) {
        console_command_result_t r = submit(out, IPC_USB_REQUEST_HUB, port, 0);
        if (r != COMMAND_CONTINUE) return r;
      }
      return COMMAND_CONTINUE;
    }
    if (!console_arg_command(&args, "cached"))
      return message(out, "Usage: usb hubports [cached]\r\n");
    *handled = false;
    return COMMAND_CONTINUE;
  }
  args = original;
  if (console_arg_word(&args, "recover")) {
    const char *peek = args;
    if (!console_arg_word(&peek, "status"))
      return generation_request(args, out, IPC_USB_REQUEST_RECOVERY);
  }
  args = original;
  if (console_arg_word(&args, "lifecycle") && console_arg_word(&args, "port"))
    return generation_request(args, out, IPC_USB_REQUEST_LIFECYCLE);
  args = original;
  if (console_arg_command(&args, "requests")) {
    for (uint32_t port = 1; port <= 4; port++) {
      orgos_usb_request_info_result_t r = orgos_usb_discover_request(port);
      if (!r.call.status && r.result == OBS_ABSENT) continue;
      if (show(out, &r) == COMMAND_OUTPUT_ERROR) return COMMAND_OUTPUT_ERROR;
    }
    return COMMAND_CONTINUE;
  }
  args = original;
  if (console_arg_word(&args, "request")) {
    bool ack = console_arg_word(&args, "ack");
    bool timing = !ack && console_arg_word(&args, "timing");
    bool status = !ack && !timing && console_arg_word(&args, "status");
    uint32_t port;uint64_t id;
    if ((!ack && !timing && !status) || !console_arg_u32(&args, &port) ||
        !port || port > 4 || !console_arg_u64(&args, &id) || !id || !console_arg_end(args))
      return message(out, "Usage: usb request status|timing|ack <port> <id>\r\n");
    if (ack) {
      orgos_usb_request_ack_result_t r=orgos_usb_acknowledge_request(port, id);
      if (r.call.status || r.result != OBS_PRESENT) return unavailable(out, r.call, r.result);
      return formatted(out, "Request acknowledgement %u (0=new, 1=again, 2=still active); no hardware action.\r\n",
          r.outcome) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
    }
    if (timing) {
      orgos_usb_request_timing_result_t r=orgos_usb_get_request_timing(port, id);
      if (r.call.status || r.result != OBS_PRESENT) return unavailable(out, r.call, r.result);
      return formatted(out, "Request %llu: submission %llu us, admission delay %llu us, owner %llu us\r\n"
          "  First terminal inspection valid %s delay %llu us; MIDI gap valid %s max %llu us over %llu passes\r\n",
          (unsigned long long)r.info.id, (unsigned long long)r.info.submission_us,
          (unsigned long long)r.info.admission_delay_us, (unsigned long long)r.info.owner_us,
          r.info.inspected ? "Yes" : "No", (unsigned long long)r.info.completion_to_inspection_us,
          r.info.maximum_midi_gap_valid ? "Yes" : "No", (unsigned long long)r.info.maximum_midi_gap_us,
          (unsigned long long)r.info.midi_passes) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
    }
    orgos_usb_request_info_result_t r=orgos_usb_inspect_request(port, id);
    return show(out, &r);
  }
  *handled = false;
  return COMMAND_CONTINUE;
}
