#include "midi_common.h"
#include "presentation.h"
#include "args.h"
#include <orgos/midi.h>

const char *console_midi_result_name(uint32_t code) {
  static const char *const names[]={"OK","EMPTY","NOT_OPEN","DISCONNECTED",
    "BUSY","QUEUE_FULL","FAILED","INVALID_ARGUMENT","NOT_DEFINED",
    "AMBIGUOUS","DATA_LOST","STALE","TABLE_FULL","INSTANCE_FULL",
    "ID_EXHAUSTED","CLEANUP_PENDING","CLEANUP_BLOCKED","UNBOUND"};
  return code<=IPC_MIDI_UNBOUND ? names[code] : "INVALID_RESULT";
}
console_command_result_t console_midi_error(console_command_output_t out,
    orgos_observation_call_t call, uint32_t result) {
  if (call.bad_reply) return message(out,"Malformed MIDI reply; reconcile resources.\r\n");
  if (call.status==SYSCALL_EACCES) return message(out,"MIDI authority denied.\r\n");
  if (call.status) return formatted(out,
      "MIDI transport %lld; accepted resources may remain.\r\n",
      (long long)call.status) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  return formatted(out,"MIDI result %s (%u).\r\n",console_midi_result_name(result),result) ?
      COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}

bool console_midi_target(const char **args, console_midi_target_t *target,
    bool session) {
  target->exact=console_arg_word(args,session ? "session" : "resource");
  return console_arg_u64(args,&target->id) && target->id &&
      (target->exact || target->id<=CONSOLE_MIDI_PORT_LIMIT);
}
console_command_result_t console_midi_resolve(console_command_output_t out,
    console_midi_target_t *target, bool session) {
  if (target->exact) return COMMAND_CONTINUE;
  uint64_t after=0, selected=0;
  unsigned int matches=0;
  unsigned int capacity=session ? IPC_MIDI_SESSION_INSTANCE_CAPACITY :
      IPC_MIDI_INSTANCE_CAPACITY;
  for (unsigned int n=0; n<capacity; n++) {
    orgos_observation_call_t call;
    uint32_t result;
    bool valid;
    uint64_t id, port;
    if (session) {
      orgos_midi_session_result_t r=orgos_midi_session_next(after);
      call=r.call; result=r.result; valid=r.valid; id=r.info.id; port=r.info.port;
    } else {
      orgos_midi_resource_result_t r=orgos_midi_resource_next(after);
      call=r.call; result=r.result; valid=r.valid; id=r.info.id; port=r.info.port;
    }
    if (call.status || (!valid && result!=IPC_MIDI_EMPTY)) {
      target->id=0;
      return console_midi_error(out,call,result);
    }
    if (result==IPC_MIDI_EMPTY) break;
    after=id;
    if (port==target->id) { matches++; selected=id; }
  }
  if (matches!=1) {
    target->id=0;
    return message(out,"Select one exact resource/session; missing or ambiguous logical port.\r\n");
  }
  target->id=selected;
  return COMMAND_CONTINUE;
}
console_command_result_t console_midi_select_resource(console_command_output_t out,
    uint64_t *id, bool exact) {
  console_midi_target_t target={*id,exact};
  console_command_result_t result=console_midi_resolve(out,&target,false);
  *id=target.id;
  return result;
}
