#include "midi_port_commands.h"
#include "midi_io_commands.h"
#include "midi_work.h"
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
static const char *binding_name(uint64_t state) {
  return state==IPC_MIDI_BINDING_BOUND ? "BOUND" :
      state==IPC_MIDI_BINDING_AMBIGUOUS ? "AMBIGUOUS" : "UNBOUND";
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
static console_command_result_t show_definition(console_command_output_t out,
    const orgos_midi_definition_result_t *r) {
  if (r->call.status || !r->valid) return console_midi_error(out,r->call,r->result);
  const orgos_midi_definition_t *i=&r->info;
  return formatted(out,
      "Port %llu serial %llu %s: %s, generation %llu\r\n"
      "  Key %llu/%llu %04llx:%04llx cable %llu; transitions %llu pending, %llu lost\r\n",
      (unsigned long long)i->id,(unsigned long long)i->serial,
      i->direction == IPC_MIDI_DIRECTION_IN ? "IN" : "OUT",
      binding_name(i->binding),
      (unsigned long long)i->generation,(unsigned long long)i->root,
      (unsigned long long)i->hub,(unsigned long long)i->vendor,
      (unsigned long long)i->product,(unsigned long long)i->cable,
      (unsigned long long)i->pending_changes,(unsigned long long)i->changes_dropped) ?
      COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}
static console_command_result_t show_resource(console_command_output_t out,
    const orgos_midi_resource_t *i) {
  return formatted(out,
      "Resource %llu: port %llu serial %llu original generation %llu; native %s\r\n"
      "  Current serial/generation %llu/%llu, %s; association %llu; retired %llu\r\n"
      "  Cable queue valid %llu: %llu/%llu peak %llu, lost %llu overflow %llu dropped %llu\r\n"
      "  Definition retirement loss valid %llu: dropped %llu, missed %llu\r\n"
      "  Native open/inspection %llu/%llu us.\r\n",
      (unsigned long long)i->id,(unsigned long long)i->port,
      (unsigned long long)i->serial,(unsigned long long)i->generation,
      console_midi_result_name((uint32_t)i->native_status),(unsigned long long)i->current_serial,
      (unsigned long long)i->current_generation,binding_name(i->current_binding),
      (unsigned long long)i->state,
      (unsigned long long)i->retired_depth,(unsigned long long)i->queue_valid,
      (unsigned long long)i->queue_depth,(unsigned long long)i->queue_capacity,
      (unsigned long long)i->queue_peak,(unsigned long long)i->data_lost,
      (unsigned long long)i->overflow,(unsigned long long)i->dropped,
      (unsigned long long)i->retirement_accounting_valid,
      (unsigned long long)i->definition_retired_dropped,
      (unsigned long long)i->definition_retirement_missed,
      (unsigned long long)i->open_us,(unsigned long long)i->inspect_us) ?
      COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}
static console_command_result_t resources(console_command_output_t out,
    uint32_t port, bool close) {
  uint64_t after=0, selected=0;
  unsigned int matches=0;
  for (unsigned int n=0;n<IPC_MIDI_INSTANCE_CAPACITY;n++) {
    orgos_midi_resource_result_t r=orgos_midi_resource_next(after);
    if (r.call.status) return console_midi_error(out,r.call,r.result);
    if (r.result == IPC_MIDI_EMPTY) break;
    if (!r.valid) return console_midi_error(out,r.call,r.result);
    after=r.info.id;
    if (port && r.info.port != port) continue;
    selected=r.info.id;matches++;
    if (!close && show_resource(out,&r.info) == COMMAND_OUTPUT_ERROR)
      return COMMAND_OUTPUT_ERROR;
  }
  if (close) {
    if (matches != 1) return message(out,
        "Close needs one matching resource; use close resource ID.\r\n");
    orgos_midi_mutation_result_t r=orgos_midi_close(selected);
    if (r.call.status || !r.valid) return console_midi_error(out,r.call,r.result);
    return formatted(out,"Released resource %llu; native close %llu us.\r\n",
        (unsigned long long)r.id,(unsigned long long)r.duration_us) ?
        COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  return COMMAND_CONTINUE;
}
static console_command_result_t port_management(const char *args,
    console_command_output_t out, bool *handled) {
  *handled=false;
  if (!console_arg_word(&args,"port")) return COMMAND_CONTINUE;
  *handled=true;
  const char *original=args;
  if (console_arg_command(&args,"list")) {
    uint32_t after=0;
    for (unsigned int n=0;n<32;n++) {
      orgos_midi_definition_result_t r=orgos_midi_definition_next(after);
      if (r.call.status) return console_midi_error(out,r.call,r.result);
      if (r.result == IPC_MIDI_EMPTY) break;
      if (!r.valid) return console_midi_error(out,r.call,r.result);
      after=(uint32_t)r.info.id;
      if (show_definition(out,&r) == COMMAND_OUTPUT_ERROR) return COMMAND_OUTPUT_ERROR;
    }
    return COMMAND_CONTINUE;
  }
  if (console_arg_command(&args,"resources")) return resources(out,0,false);
  args=original;
  if (console_arg_word(&args,"resource")) {
    uint64_t id;
    if (!console_arg_u64(&args,&id) || !id || !console_arg_end(args)) goto usage;
    orgos_midi_resource_result_t r=orgos_midi_resource_get(id);
    return r.call.status || !r.valid ? console_midi_error(out,r.call,r.result) : show_resource(out,&r.info);
  }
  args=original;
  if (console_arg_word(&args,"bind")) {
    uint32_t id,generation,cable,direction;
    if (!console_arg_u32(&args,&id) || !id || id>32) goto usage;
    if (console_arg_word(&args,"in")) direction=IPC_MIDI_DIRECTION_IN;
    else if (console_arg_word(&args,"out")) direction=IPC_MIDI_DIRECTION_OUT;
    else goto usage;
    if (!console_arg_u32(&args,&generation) || !generation ||
        !console_arg_u32(&args,&cable) || cable>=16 || !console_arg_end(args)) goto usage;
    orgos_midi_definition_result_t r=orgos_midi_bind(id,0,generation,cable,direction);
    return show_definition(out,&r);
  }
  args=original;
  bool close=console_arg_word(&args,"close");
  if (close && console_arg_word(&args,"resource")) {
    uint64_t id;
    if (!console_arg_u64(&args,&id) || !id || !console_arg_end(args)) goto usage;
    orgos_midi_mutation_result_t r=orgos_midi_close(id);
    if (r.call.status || !r.valid) return console_midi_error(out,r.call,r.result);
    return formatted(out,"Released resource %llu; native close %llu us.\r\n",
        (unsigned long long)r.id,(unsigned long long)r.duration_us) ?
        COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  bool open=!close && console_arg_word(&args,"open");
  bool clear=!close && !open && console_arg_word(&args,"clear");
  bool change=!close && !open && !clear && console_arg_word(&args,"change");
  bool dequeue=!close && !open && !clear && !change && console_arg_word(&args,"dequeue");
  bool status=!close && !open && !clear && !change && !dequeue && console_arg_word(&args,"status");
  uint32_t id;
  if ((!close && !open && !clear && !change && !dequeue && !status) ||
      !console_arg_u32(&args,&id) || !id || id>32 || !console_arg_end(args)) goto usage;
  if (close) return resources(out,id,true);
  orgos_midi_definition_result_t d=orgos_midi_definition_get(id,0);
  if (d.call.status || !d.valid) return console_midi_error(out,d.call,d.result);
  if (open || clear) {
    orgos_midi_mutation_result_t r=open ?
        orgos_midi_open(id,(uint32_t)d.info.serial,(uint32_t)d.info.generation) :
        orgos_midi_remove(id,(uint32_t)d.info.serial);
    if (r.call.status || !r.valid) return console_midi_error(out,r.call,r.result);
    return formatted(out,"%s %llu (port %u), operation %llu us.\r\n",
        open ? "Acquired resource" : "Removed definition",
        (unsigned long long)r.id,id,(unsigned long long)r.duration_us) ?
        COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  if (dequeue) {
    orgos_midi_change_result_t r=orgos_midi_change_dequeue(id,(uint32_t)d.info.serial);
    if (r.call.status || !r.valid) return console_midi_error(out,r.call,r.result);
    return formatted(out,"Shared transition: %llu/%llu -> %llu/%llu.\r\n",
        (unsigned long long)r.previous,(unsigned long long)r.previous_generation,
        (unsigned long long)r.current,(unsigned long long)r.current_generation) ?
        COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
  if (show_definition(out,&d) == COMMAND_OUTPUT_ERROR) return COMMAND_OUTPUT_ERROR;
  return status ? resources(out,id,false) : COMMAND_CONTINUE;
usage:
  return message(out,"Usage: midi port list|bind ID in|out G C|status ID|clear ID|open ID|close ID|close resource R|resources|resource R|change ID|dequeue ID\r\n");
}

// Keep management snapshots off background work nested in I/O presentation.
console_command_result_t console_midi_ports(const char *args,
    console_command_output_t out, bool *handled) {
  console_command_result_t result=console_midi_work_command(args,out,handled);
  if (*handled) return result;
  result=console_midi_io(args,out,handled);
  return *handled ? result : port_management(args,out,handled);
}
