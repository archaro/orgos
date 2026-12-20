#include "midi_io_commands.h"
#include "midi_port_commands.h"
#include "midi_work.h"
#include "presentation.h"
#include "args.h"
#include <orgos/midi.h>

typedef struct {uint64_t id;bool explicit;} target_t;
static bool target(const char **args,target_t *t,bool session) {
  t->explicit=console_arg_word(args,session ? "session" : "resource");
  return console_arg_u64(args,&t->id) && t->id && (t->explicit || t->id<=32);
}
static console_command_result_t resolve(console_command_output_t out,target_t *t,bool session) {
  if (t->explicit) return COMMAND_CONTINUE;
  uint64_t after=0,selected=0;unsigned int matches=0;
  for (unsigned int n=0;n<32;n++) {
    orgos_observation_call_t call;uint32_t result;bool valid;uint64_t id,port;
    if (session) {
      orgos_midi_session_result_t r=orgos_midi_session_next(after);
      call=r.call;result=r.result;valid=r.valid;id=r.info.id;port=r.info.port;
    } else {
      orgos_midi_resource_result_t r=orgos_midi_resource_next(after);
      call=r.call;result=r.result;valid=r.valid;id=r.info.id;port=r.info.port;
    }
    if (call.status || (!valid && result!=IPC_MIDI_EMPTY)) {
      t->id=0;return console_midi_error(out,call,result);
    }
    if (result==IPC_MIDI_EMPTY) break;
    after=id;if (port==t->id) {matches++;selected=id;}
  }
  if (matches!=1) {
    t->id=0;return message(out,"Select one exact resource/session; missing or ambiguous logical port.\r\n");
  }
  t->id=selected;return COMMAND_CONTINUE;
}
console_command_result_t console_midi_select_resource(console_command_output_t out,
    uint64_t *id, bool exact) {
  target_t t={*id,exact};
  console_command_result_t result=resolve(out,&t,false);
  *id=t.id;return result;
}
static bool hex(const char **args,uint8_t *byte) {
  const char *p=console_arg_skip(*args);
  unsigned int a=console_arg_digit(p[0]);
  if (a>=16) return false;
  unsigned int b=console_arg_digit(p[1]);
  if (b>=16 || (p[2] && !console_arg_space(p[2]))) return false;
  *byte=(uint8_t)(16*a+b);*args=console_arg_skip(p+2);return true;
}
static console_command_result_t session_info(console_command_output_t out,
    const orgos_midi_session_result_t *r) {
  if (r->call.status || !r->valid) return console_midi_error(out,r->call,r->result);
  const orgos_midi_session_t *i=&r->info;
  return formatted(out,
      "Session %llu resource %llu port %llu G%llu C%llu: state %llu, result %s\r\n"
      "  Native %s claim %llu, accepted %llu (saturated %llu), staged %llu fragments %llu\r\n"
      "  Last %s prefix %llu, %llu us; reclaim %llu; termination %llu/native %s. Local evidence only.\r\n",
      (unsigned long long)i->id,(unsigned long long)i->resource,
      (unsigned long long)i->port,(unsigned long long)i->generation,
      (unsigned long long)i->cable,(unsigned long long)i->state,
      console_midi_result_name(r->result),console_midi_result_name((uint32_t)i->native_status),
      (unsigned long long)i->claim_present,(unsigned long long)i->accepted_total,
      (unsigned long long)i->accepted_saturated,(unsigned long long)i->staged,
      (unsigned long long)i->fragments,console_midi_result_name((uint32_t)i->last_result),
      (unsigned long long)i->last_accepted,(unsigned long long)i->duration_us,
      (unsigned long long)i->reclaim,(unsigned long long)i->termination,
      console_midi_result_name((uint32_t)i->termination_status)) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}
console_command_result_t console_midi_io(const char *args,
    console_command_output_t out,bool *handled) {
  *handled=true;
  if (console_arg_word(&args,"cleanup")) {
    uint32_t context;uint64_t instance;
    if (!console_arg_u32(&args,&context) || context>1 ||
        !console_arg_u64(&args,&instance) || !instance || !console_arg_end(args)) goto usage;
    orgos_midi_cleanup_result_t r=orgos_midi_cleanup(context,instance);
    if (r.call.status || !r.valid) return console_midi_error(out,r.call,r.result);
    return formatted(out,"Cleanup: resources %llu sessions %llu blocked %llu; phase %llu result %s, %llu us, %llu attempts.\r\n",
        (unsigned long long)r.info.resources,(unsigned long long)r.info.sessions,
        (unsigned long long)r.info.blocked,(unsigned long long)r.info.phase,
        console_midi_result_name((uint32_t)r.info.result),(unsigned long long)r.info.duration_us,
        (unsigned long long)r.info.attempts) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  if (!console_arg_word(&args,"port")) {*handled=false;return COMMAND_CONTINUE;}
  const char *original=args;
  bool read=console_arg_word(&args,"read");
  bool write=!read && console_arg_word(&args,"write");
  if (read || write) {
    target_t t;uint8_t bytes[3]={0};unsigned int count=0;
    if (!target(&args,&t,false)) goto usage;
    if (write) {
      while (!console_arg_end(args))
        if (count==3 || !hex(&args,&bytes[count++])) goto usage;
      if (!count) goto usage;
    } else if (!console_arg_end(args)) goto usage;
    console_command_result_t selected=resolve(out,&t,false);
    if (!t.id || selected!=COMMAND_CONTINUE) return selected;
    if (console_midi_work_conflict(t.id,read))
      return message(out,"Resource has active application policy; stop it first.\r\n");
    if (write) {
      orgos_midi_io_result_t r=orgos_midi_write(t.id,bytes[0],count,bytes[1],bytes[2]);
      if (r.call.status || r.result!=IPC_MIDI_OK) return console_midi_error(out,r.call,r.result);
      return formatted(out,"Short message locally accepted, %llu us; delivery unconfirmed.\r\n",
          (unsigned long long)r.duration_us) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
    }
    orgos_midi_event_result_t r=orgos_midi_read(t.id);
    if (r.call.status || r.result!=IPC_MIDI_OK) return console_midi_error(out,r.call,r.result);
    static const char *const names[]={"NONE","SHORT","BEGIN","DATA","END","ABORT"};
    const orgos_midi_event_t *i=&r.info;
    return formatted(out,"Event %s resource %llu G%llu C%llu retired %llu: %02llx %02llx %02llx length %llu byte %02llx; %llu us.\r\n",
        names[i->type],(unsigned long long)i->resource,(unsigned long long)i->generation,
        (unsigned long long)i->cable,(unsigned long long)i->retired,
        (unsigned long long)i->status,(unsigned long long)i->data0,(unsigned long long)i->data1,
        (unsigned long long)i->length,(unsigned long long)i->byte,
        (unsigned long long)i->duration_us) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  args=original;
  if (!console_arg_word(&args,"sysex")) {*handled=false;return COMMAND_CONTINUE;}
  if (console_arg_command(&args,"sessions")) {
    uint64_t after=0;
    for (unsigned int n=0;n<32;n++) {
      orgos_midi_session_result_t r=orgos_midi_session_next(after);
      if (r.call.status || (!r.valid && r.result!=IPC_MIDI_EMPTY)) return console_midi_error(out,r.call,r.result);
      if (r.result==IPC_MIDI_EMPTY) break;
      after=r.info.id;
      if (session_info(out,&r)==COMMAND_OUTPUT_ERROR) return COMMAND_OUTPUT_ERROR;
    }
    return COMMAND_CONTINUE;
  }
  bool begin=console_arg_word(&args,"begin");
  bool payload=!begin && console_arg_word(&args,"write");
  bool end=!begin && !payload && console_arg_word(&args,"end");
  bool cancel=!begin && !payload && !end && console_arg_word(&args,"cancel");
  bool release=!begin && !payload && !end && !cancel && console_arg_word(&args,"release");
  bool status=!begin && !payload && !end && !cancel && !release && console_arg_word(&args,"status");
  target_t t;uint8_t bytes[IPC_MIDI_PAYLOAD_MAX];size_t count=0;
  if ((!begin && !payload && !end && !cancel && !release && !status) || !target(&args,&t,!begin)) goto usage;
  if (payload) {
    while (!console_arg_end(args))
      if (count==sizeof(bytes) || !hex(&args,&bytes[count]) || bytes[count++]>=128) goto usage;
  } else if (!console_arg_end(args)) goto usage;
  console_command_result_t selected=resolve(out,&t,!begin);
  if (!t.id || selected!=COMMAND_CONTINUE) return selected;
  if (begin && console_midi_work_conflict(t.id,false))
    return message(out,"Stop generation before acquiring SysEx on this resource.\r\n");
  if (begin || release) {
    orgos_midi_io_result_t r=begin ? orgos_midi_sysex_begin(t.id) : orgos_midi_session_release(t.id);
    if (r.call.status || r.result!=IPC_MIDI_OK) return console_midi_error(out,r.call,r.result);
    return formatted(out,"%s session %llu; %llu us.\r\n",begin ? "Acquired" : "Released",
        (unsigned long long)r.id,(unsigned long long)r.duration_us) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  if (payload) {
    orgos_midi_payload_result_t r=orgos_midi_sysex_payload(t.id,bytes,count);
    if (r.call.status || !r.valid) return console_midi_error(out,r.call,r.result);
    return formatted(out,"SysEx prefix %llu/%llu locally accepted: %s, state %llu; retry only definite unaccepted suffix.\r\n",
        (unsigned long long)r.accepted,(unsigned long long)count,console_midi_result_name(r.result),
        (unsigned long long)r.state) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  orgos_midi_session_result_t r=status ? orgos_midi_session_get(t.id) :
      cancel ? orgos_midi_sysex_cancel(t.id) : orgos_midi_sysex_end(t.id);
  return session_info(out,&r);
usage:
  return message(out,"MIDI I/O: read|write [resource R|ID]; sysex begin [resource R|ID]; write|end|cancel|status|release [session S|ID]; sysex sessions; cleanup CTX INSTANCE.\r\n");
}
