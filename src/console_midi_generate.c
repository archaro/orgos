#include "console.h"
#include "console_args.h"
#include "console_midi_internal.h"
#include "timer.h"

typedef enum {
  GENERATE_IDLE,
  GENERATE_RUNNING,
  GENERATE_COMPLETE,
  GENERATE_CANCELLED,
  GENERATE_FAILED
} generate_state_t;

static struct {
  generate_state_t state;
  midi_port_handle_t handle;
  unsigned int requested;
  unsigned int rate;
  unsigned int accepted;
  uint64_t period_us;
  uint64_t started_us;
  uint64_t ended_us;
  uint64_t due_us;
  uint64_t backpressure;
  midi_status_t terminal;
  uint64_t run;
} generator;
static uint64_t next_run; // Never reused, including across diagnostic reset.

void console_midi_generate_progress(console_midi_progress_t *progress) {
  progress->generating = generator.state == GENERATE_RUNNING;
  progress->generated_complete = generator.state == GENERATE_COMPLETE;
  progress->generated = generator.accepted;
  progress->requested = generator.requested;
}

static void generate_finish(generate_state_t state, midi_status_t status) {
  generator.state = state;
  generator.terminal = status;
  generator.ended_us = timer_now_us();
}

static midi_status_t generate_permission(void) {
  midi_port_handle_info_t info = {0};
  midi_status_t status = midi_port_get_handle_info(&generator.handle, &info);
  return status == MIDI_STATUS_OK ? info.status : status;
}

midi_status_t console_midi_generate_start_handle(
    const midi_port_handle_t *handle, unsigned int count, unsigned int rate,
    uint64_t *run) {
  if (!run)
    return MIDI_STATUS_INVALID_ARGUMENT;
  *run = 0;
  if (!handle || !count || !rate || rate > 1000U)
    return MIDI_STATUS_INVALID_ARGUMENT;
  if (generator.state == GENERATE_RUNNING || next_run == UINT64_MAX)
    return MIDI_STATUS_BUSY;
  midi_port_handle_info_t info = {0};
  midi_status_t status = midi_port_get_handle_info(handle, &info);
  if (status == MIDI_STATUS_OK)
    status = info.status;
  if (status == MIDI_STATUS_OK && handle->direction != MIDI_PORT_OUT)
    status = MIDI_STATUS_INVALID_ARGUMENT;
  if (status == MIDI_STATUS_OK && (info.sysex_active ||
      info.service_queue_depth || info.service_in_flight))
    status = MIDI_STATUS_BUSY;
  if (status != MIDI_STATUS_OK)
    return status;
  generator = (typeof(generator)){
    .state = GENERATE_RUNNING, .handle = *handle, .requested = count,
    .rate = rate, .period_us = (1000000ULL + rate - 1U) / rate,
    .started_us = timer_now_us(), .terminal = MIDI_STATUS_OK,
    .run = ++next_run
  };
  generator.due_us = generator.started_us + generator.period_us;
  *run = generator.run;
  return MIDI_STATUS_OK;
}

void console_midi_generate_stop(uint64_t run) {
  if (!run || run != generator.run || generator.state != GENERATE_RUNNING)
    return;
  midi_status_t status = generate_permission();
  generate_finish(status == MIDI_STATUS_OK ?
      GENERATE_CANCELLED : GENERATE_FAILED, status);
}

void console_midi_generate_service(void) {
  if (generator.state != GENERATE_RUNNING)
    return;
  // Inspect even before the next deadline: a slow rate must not hide a
  // revoked capability. The copied handle never follows a replacement.
  midi_status_t status = generate_permission();
  if (status != MIDI_STATUS_OK) {
    generate_finish(GENERATE_FAILED, status);
    return;
  }
  if (timer_now_us() < generator.due_us)
    return;

  midi_short_message_t message = {
    .status = 0xbeU, .data = {0x67U, generator.accepted & 0x7fU},
    .length = 3U
  };
  status = midi_port_write(&generator.handle, &message);
  if (status == MIDI_STATUS_QUEUE_FULL) {
    generator.backpressure++;
    return; // Same message next iteration; nothing was accepted.
  }
  if (status != MIDI_STATUS_OK) {
    generate_finish(GENERATE_FAILED, status);
    return;
  }
  generator.accepted++;
  if (generator.accepted == generator.requested) {
    generate_finish(GENERATE_COMPLETE, MIDI_STATUS_OK);
    return;
  }
  // Pace from this acceptance, not an expired schedule. One attempt per
  // iteration, with no accumulated quota or catch-up burst after delay.
  generator.due_us = timer_now_us() + generator.period_us;
}

static void generate_status(void) {
  const char *state = "IDLE";
  switch (generator.state) {
    case GENERATE_RUNNING: state = "RUNNING"; break;
    case GENERATE_COMPLETE: state = "COMPLETE"; break;
    case GENERATE_CANCELLED: state = "CANCELLED"; break;
    case GENERATE_FAILED: state = "FAILED"; break;
    default: break;
  }
  uint64_t elapsed = generator.state == GENERATE_IDLE ? 0U :
      (generator.state == GENERATE_RUNNING ? timer_now_us() :
       generator.ended_us) - generator.started_us;
  // accepted is bounded by the uint32 command count, so this cannot
  // overflow uint64. Report thousandths without floating-point support.
  uint64_t milli_rate = elapsed ?
      (uint64_t)generator.accepted * 1000000000ULL / elapsed : 0U;
  console_printf("MIDI transmit generation:\n State      : %s\n"
      " Port       : %u\n Generation : %u\n Requested  : %u\n"
      " Rate       : %u messages/s\n Accepted   : %u\n Next value : %u\n"
      " Elapsed    : %llu us\n Achieved   : %llu.%03llu messages/s\n"
      " Backpressure: %llu\n Terminal   : %s\n", state,
      generator.handle.port, generator.handle.generation,
      generator.requested, generator.rate, generator.accepted,
      generator.accepted & 127U, (unsigned long long)elapsed,
      (unsigned long long)(milli_rate / 1000U),
      (unsigned long long)(milli_rate % 1000U),
      (unsigned long long)generator.backpressure,
      midi_status_name(generator.terminal));
  console_puts(" API acceptance only; inspect output drain/losses and "
      "external capture.\n");
}

void console_midi_generate_command(const char *args,
    const midi_port_handle_t handles[MIDI_PORT_CAPACITY]) {
  if (console_arg_word(&args, "start")) {
    unsigned int id, count, rate;
    if (!console_arg_uint(&args, &id) || id == 0U ||
        id > MIDI_PORT_CAPACITY || !console_arg_uint(&args, &count) ||
        count == 0U || !console_arg_uint(&args, &rate) || rate == 0U ||
        rate > 1000U || !console_arg_end(args))
      goto usage;
    if (generator.state == GENERATE_RUNNING) {
      console_puts("Generator already running; stop before restarting.\n");
      return;
    }
    uint64_t run;
    midi_status_t status = console_midi_generate_start_handle(
        &handles[id - 1U], count, rate, &run);
    if (status != MIDI_STATUS_OK) {
      console_printf("MIDI generator start: %s\n", midi_status_name(status));
      return;
    }
    console_puts("MIDI transmit generator: STARTED (channel 15, CC 103).\n");
    generate_status();
    return;
  }
  if (console_arg_command(&args, "stop")) {
    console_midi_generate_stop(generator.run);
    generate_status();
    return;
  }
  if (console_arg_command(&args, "reset")) {
    // Only diagnostic state is forgotten. Neither stop nor reset closes
    // the handle, clears a transport queue or discards accepted output.
    generator.state = GENERATE_IDLE;
    generator.handle = (midi_port_handle_t){0};
    generator.requested = generator.rate = generator.accepted = 0U;
    generator.backpressure = 0U;
    generator.terminal = MIDI_STATUS_OK;
    console_puts("Generator reset; accepted output remains with service.\n");
    return;
  }
  if (console_arg_command(&args, "status")) {
    generate_status();
    return;
  }
usage:
  console_puts("Usage: midi port generate "
      "[start <id> <count> <rate 1..1000> | status | stop | reset]\n");
}
