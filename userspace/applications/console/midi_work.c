#include "midi_work.h"
#include "midi_common.h"
#include "presentation.h"
#include "args.h"
#include <orgos/midi.h>
#include <orgos/time.h>
#include <orgos/syscall.h>

// These are application policy records, never native ownership objects.
typedef struct { uint64_t id, port, serial, generation, cable, direction; } pin_t;
typedef struct { orgos_observation_call_t call; uint32_t result; } fault_t;
typedef enum { NO_FAILURE, DISCONNECTED, STALE, READ_FAILED, TRANSPORT,
  TIME_FAILED, COUNTER_FULL } failure_t;
// Only the event provenance/payload displayed for the first mismatch.
typedef struct {
  uint64_t resource, port, serial, generation, cable, type;
  uint64_t status, length, data0, data1, byte, retired;
} mismatch_event_t;
typedef struct {
  pin_t pin;
  bool automatic, running;
  uint32_t expected;
  uint64_t observed, mismatches, first_position;
  mismatch_event_t first;
  failure_t failure;
  fault_t fault;
} verifier_t;
typedef enum { IDLE, RUNNING, COMPLETE, CANCELLED, FAILED } generate_state_t;
typedef struct {
  pin_t pin;
  generate_state_t state;
  uint32_t requested, rate, accepted;
  uint64_t period, started, due, last, backpressure;
  bool timing_valid;
  failure_t failure;
  fault_t fault;
} generator_t;
static verifier_t verifier, shown_verifier;
static generator_t generator, shown_generator;
static struct {
  uint64_t cycles, last, max_gap, max_duration;
  bool have_last, timing_valid;
} work;

static bool failed(fault_t f) { return f.call.status || f.call.bad_reply; }
static bool permission(pin_t pin, fault_t *fault, failure_t *failure) {
  orgos_midi_resource_result_t r = orgos_midi_resource_get(pin.id);
  *fault = (fault_t){r.call, r.result};
  if (failed(*fault)) { *failure=TRANSPORT; return false; }
  if (!r.valid || r.result != IPC_MIDI_OK) {
    *failure = r.result == IPC_MIDI_STALE ? STALE : READ_FAILED;
    return false;
  }
  const orgos_midi_resource_t *i=&r.info;
  bool stale = i->id!=pin.id || i->port!=pin.port || i->serial!=pin.serial ||
      i->generation!=pin.generation || i->cable!=pin.cable ||
      i->direction!=pin.direction || i->current_serial!=pin.serial ||
      (i->current_binding==IPC_MIDI_BINDING_BOUND &&
       i->current_generation!=pin.generation);
  if (stale) { fault->result=IPC_MIDI_STALE; *failure=STALE; return false; }
  if (i->native_status != IPC_MIDI_OK) {
    fault->result=(uint32_t)i->native_status;
    *failure=i->native_status==IPC_MIDI_DISCONNECTED ? DISCONNECTED : READ_FAILED;
    return false;
  }
  return true;
}
static void verify_failure(fault_t fault, failure_t failure) {
  verifier.running=false; verifier.fault=fault; verifier.failure=failure;
}
static bool verify_permission(void) {
  fault_t f; failure_t why;
  if (permission(verifier.pin,&f,&why)) return true;
  verify_failure(f,why); return false;
}
static unsigned int verify_drain(unsigned int limit) {
  if (!verifier.running) return 0;
  unsigned int drained=0;
  while (drained<limit) {
    if (verifier.observed==UINT64_MAX) {
      verify_failure((fault_t){0},COUNTER_FULL);break;
    }
    orgos_midi_event_result_t r=orgos_midi_read(verifier.pin.id);
    fault_t f={r.call,r.result};
    if (failed(f)) {verify_failure(f,TRANSPORT);break;}
    if (r.valid && r.result==IPC_MIDI_EMPTY) break;
    if (!r.valid || r.result!=IPC_MIDI_OK) {
      failure_t why=r.result==IPC_MIDI_STALE ? STALE :
          r.result==IPC_MIDI_DISCONNECTED ? DISCONNECTED : READ_FAILED;
      verify_failure(f,why);break;
    }
    const orgos_midi_event_t *i=&r.info;
    uint8_t expected=verifier.observed&127U;
    if (i->resource!=verifier.pin.id || i->port!=verifier.pin.port ||
        i->serial!=verifier.pin.serial || i->generation!=verifier.pin.generation ||
        i->cable!=verifier.pin.cable ||
        i->type!=IPC_MIDI_EVENT_SHORT || i->length!=3 ||
        i->status!=0xbf || i->data0!=0x66 || i->data1!=expected) {
      if (!verifier.mismatches) {
        verifier.first_position=verifier.observed+1;
        verifier.first=(mismatch_event_t){
          .resource=i->resource,.port=i->port,.serial=i->serial,
          .generation=i->generation,.cable=i->cable,.type=i->type,
          .status=i->status,.length=i->length,.data0=i->data0,
          .data1=i->data1,.byte=i->byte,.retired=i->retired};
      }
      verifier.mismatches++;
    }
    verifier.observed++;drained++;
  }
  return drained;
}
static void generate_failure(fault_t fault, failure_t failure) {
  if (failure!=TIME_FAILED) {
    orgos_uptime_result_t time=orgos_get_uptime();
    if (!time.status && time.microseconds>=generator.last) generator.last=time.microseconds;
    else generator.timing_valid=false;
  }
  generator.state=FAILED;generator.fault=fault;generator.failure=failure;
}
static bool generate_time(uint64_t *now) {
  orgos_uptime_result_t r=orgos_get_uptime();
  if (r.status || r.microseconds<generator.last) {
    generator.timing_valid=false;
    generate_failure((fault_t){.call={r.status,false}},TIME_FAILED);
    return false;
  }
  *now=generator.last=r.microseconds;return true;
}
static bool generate_permission(void) {
  fault_t f;failure_t why;
  if (permission(generator.pin,&f,&why)) return true;
  generate_failure(f,why);return false;
}
// Keep transmit temporaries off the receive/presentation stack path.
static void __attribute__((noinline)) generate_step(void) {
  if (generator.state!=RUNNING || !generate_permission()) return;
  uint64_t now;
  if (!generate_time(&now) || now<generator.due) return;
  orgos_midi_io_result_t r=orgos_midi_write(generator.pin.id,0xbe,3,
      0x67,generator.accepted&127U);
  fault_t f={r.call,r.result};
  if (failed(f)) {generate_failure(f,TRANSPORT);return;}
  if (r.valid && r.result==IPC_MIDI_QUEUE_FULL && !r.accepted) {
    if (generator.backpressure==UINT64_MAX) generate_failure(f,COUNTER_FULL);
    else {
      generator.backpressure++;
      // Definite rejection only. Defer another attempt; never spin on an
      // expired generation deadline and never replay an indeterminate write.
      if (generate_time(&now)) {
        if (now>UINT64_MAX-1000) {
          generator.timing_valid=false; generate_failure((fault_t){0},TIME_FAILED);
        }
        else generator.due=now+1000;
      }
    }
    return;
  }
  if (!r.valid || r.result!=IPC_MIDI_OK || !r.accepted) {
    generate_failure(f,r.result==IPC_MIDI_DISCONNECTED ? DISCONNECTED :
        r.result==IPC_MIDI_STALE ? STALE : READ_FAILED);return;
  }
  generator.accepted++; // Definite local acceptance, even if later time fails.
  if (!generate_time(&now)) return;
  if (generator.accepted==generator.requested) {
    generator.state=COMPLETE;return;
  }
  if (generator.period>UINT64_MAX-now) {
    generate_failure((fault_t){0},TIME_FAILED);generator.timing_valid=false;return;
  }
  generator.due=now+generator.period; // No historic deadline/catch-up credit.
}
void console_midi_work(void) {
  bool active=(verifier.running && verifier.automatic) || generator.state==RUNNING;
  if (active) {
    orgos_uptime_result_t before=orgos_get_uptime();
    if (work.cycles!=UINT64_MAX) work.cycles++;
    if (!before.status && (!work.have_last || before.microseconds>=work.last)) {
      uint64_t gap=work.have_last ? before.microseconds-work.last : 0;
      if (gap>work.max_gap) work.max_gap=gap;
      work.last=before.microseconds;work.have_last=true;
    } else work.timing_valid=false;
    if (verifier.running && verifier.automatic) (void)verify_drain(32);
    generate_step();
    orgos_uptime_result_t after=orgos_get_uptime();
    if (!before.status && !after.status && after.microseconds>=before.microseconds) {
      uint64_t duration=after.microseconds-before.microseconds;
      if (duration>work.max_duration) work.max_duration=duration;
    } else work.timing_valid=false;
  }
}
int64_t console_midi_wait(void) {
  orgos_wait_t wait={.events=SYSCALL_WAIT_TERMINAL};
  if (verifier.running && verifier.automatic) {
    wait.events|=SYSCALL_WAIT_MIDI; wait.midi_resource=verifier.pin.id;
  }
  if (generator.state==RUNNING) {
    wait.events|=SYSCALL_WAIT_DEADLINE; wait.deadline_us=generator.due;
  }
  orgos_wait_result_t r=orgos_wait(&wait);
  if (r.status==SYSCALL_EINVAL && wait.midi_resource) {
    // Initial closure/staleness: confirm through the existing public read,
    // stop only this activity, then let the next cycle wait on remaining work.
    (void)verify_drain(32);
    if (!verifier.running) return SYSCALL_OK;
  }
  if (r.events & SYSCALL_WAIT_MIDI_FAILED) (void)verify_drain(32);
  if (r.events & SYSCALL_WAIT_TERMINAL_LOST) return SYSCALL_EACCES;
  return r.status;
}
bool console_midi_work_conflict(uint64_t resource, bool input) {
  return input ? verifier.running && verifier.pin.id==resource :
      generator.state==RUNNING && generator.pin.id==resource;
}
static const char *failure_name(failure_t failure) {
  static const char *const names[]={"NONE","DISCONNECTED","STALE RESOURCE",
    "READ/SERVICE FAILED","TRANSPORT UNKNOWN","TIME FAILED","COUNTER EXHAUSTED"};
  return names[failure];
}
static bool show_fault(console_command_output_t out,failure_t why,fault_t f) {
  return formatted(out,"  Failure %s; service %s; transport %lld; bad reply %u\r\n",
      failure_name(why),failed(f) ? "UNAVAILABLE" : console_midi_result_name(f.result),
      (long long)f.call.status,(unsigned int)f.call.bad_reply);
}
static bool show_pin(console_command_output_t out,pin_t p) {
  return formatted(out,"  Resource %llu port %llu serial %llu G%llu C%llu\r\n",
      (unsigned long long)p.id,(unsigned long long)p.port,
      (unsigned long long)p.serial,(unsigned long long)p.generation,
      (unsigned long long)p.cable);
}
static bool show_work(console_command_output_t out) {
  // Copy scalars before a presentation callback can run another work cycle.
  uint64_t cycles=work.cycles,gap=work.max_gap,duration=work.max_duration;
  bool valid=work.timing_valid;
  return formatted(out,"  Work cycles %llu; max sampled gap %llu us, span %llu us; timing valid %u\r\n",
      (unsigned long long)cycles,(unsigned long long)gap,
      (unsigned long long)duration,(unsigned int)valid);
}
static console_command_result_t verify_status(console_command_output_t out) {
  if (!verifier.pin.id) return message(out,"No receive verification armed.\r\n");
  if (verifier.running) (void)verify_permission();
  shown_verifier=verifier; // Stable presentation across bounded checkpoints.
  const verifier_t *v=&shown_verifier;
  const char *result=v->failure ? failure_name(v->failure) :
      v->mismatches || v->observed>v->expected ? "FAIL" :
      v->automatic && v->running ? "RUNNING" :
      v->observed==v->expected ? "PASS" : "INCOMPLETE";
  if (!formatted(out,"MIDI receive verification: %s (%s, %s)\r\n",
      result,v->automatic ? "AUTO" : "MANUAL",v->running ? "RUNNING" : "FROZEN") ||
      !show_pin(out,v->pin) || !formatted(out,
      "  Observed %llu / %u; mismatches %llu\r\n",
      (unsigned long long)v->observed,v->expected,(unsigned long long)v->mismatches) ||
      !show_fault(out,v->failure,v->fault)) return COMMAND_OUTPUT_ERROR;
  if (v->first_position) {
    const mismatch_event_t *i=&v->first;
    if (!formatted(out,"  First mismatch %llu (1-based), expected %u; resource %llu port %llu serial %llu G%llu C%llu retired %llu\r\n"
        "  Actual type %llu length %llu: %02llx %02llx %02llx byte %02llx\r\n",
        (unsigned long long)v->first_position,(unsigned int)((v->first_position-1)&127U),
        (unsigned long long)i->resource,(unsigned long long)i->port,
        (unsigned long long)i->serial,(unsigned long long)i->generation,
        (unsigned long long)i->cable,(unsigned long long)i->retired,
        (unsigned long long)i->type,(unsigned long long)i->length,
        (unsigned long long)i->status,(unsigned long long)i->data0,
        (unsigned long long)i->data1,(unsigned long long)i->byte)) return COMMAND_OUTPUT_ERROR;
  }
  return show_work(out) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}
static console_command_result_t generate_status(console_command_output_t out) {
  if (generator.state==RUNNING) (void)generate_permission();
  if (generator.state==RUNNING) {
    uint64_t now;
    (void)generate_time(&now);
  }
  shown_generator=generator;
  const generator_t *g=&shown_generator;
  uint64_t elapsed=g->state==IDLE ? 0 : g->last-g->started;
  uint64_t rate=elapsed && g->timing_valid ? (uint64_t)g->accepted*1000000000ULL/elapsed : 0;
  static const char *const states[]={"IDLE","RUNNING","COMPLETE","CANCELLED","FAILED"};
  if (!formatted(out,"MIDI transmit generation: %s\r\n",states[g->state]) ||
      !show_pin(out,g->pin) || !formatted(out,
      "  Requested %u rate %u/s; accepted %u next %u; backpressure %llu\r\n"
      "  Elapsed %llu us; achieved %llu.%03llu/s; timing valid %u\r\n"
      "  Local acceptance only; USB completion and external delivery unconfirmed.\r\n",
      g->requested,g->rate,g->accepted,g->accepted&127U,
      (unsigned long long)g->backpressure,(unsigned long long)elapsed,
      (unsigned long long)(rate/1000),(unsigned long long)(rate%1000),
      (unsigned int)g->timing_valid) || !show_fault(out,g->failure,g->fault)) return COMMAND_OUTPUT_ERROR;
  return show_work(out) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}
static console_command_result_t start(const char *args,bool input,
    console_command_output_t out) {
  bool exact=console_arg_word(&args,"resource");
  uint64_t id;uint32_t count,rate=0;
  if (!console_arg_u64(&args,&id) || !id || (!exact && id>CONSOLE_MIDI_PORT_LIMIT) ||
      !console_arg_u32(&args,&count) || !count ||
      (!input && (!console_arg_u32(&args,&rate) || !rate || rate>1000)))
    return message(out,"Invalid start arguments.\r\n");
  bool automatic=input && console_arg_word(&args,"auto");
  if (!console_arg_end(args)) return message(out,"Invalid start arguments.\r\n");
  if (!input && generator.state==RUNNING) return message(out,"Generator already running; stop first.\r\n");
  console_command_result_t selected=console_midi_select_resource(out,&id,exact);
  if (!id || selected!=COMMAND_CONTINUE) return selected;
  orgos_midi_readiness_result_t r=orgos_midi_resource_readiness(id);
  if (r.call.status || !r.valid || r.result!=IPC_MIDI_OK)
    return console_midi_error(out,r.call,r.result);
  if (r.info.native_status!=IPC_MIDI_OK)
    return console_midi_error(out,(orgos_observation_call_t){0},r.info.native_status);
  if (!r.info.ready || r.info.direction!=(input ? IPC_MIDI_DIRECTION_IN : IPC_MIDI_DIRECTION_OUT))
    return message(out,"Bound opened resource and empty definition/device queues required.\r\n");
  pin_t pin={id,r.info.port,r.info.serial,r.info.generation,r.info.cable,r.info.direction};
  bool new_epoch=!(verifier.running && verifier.automatic) && generator.state!=RUNNING;
  if (input) {
    verifier=(verifier_t){.pin=pin,.automatic=automatic,
      .running=true,.expected=count};
  } else {
    orgos_uptime_result_t time=orgos_get_uptime();
    uint64_t period=(1000000ULL+rate-1)/rate;
    if (time.status || period>UINT64_MAX-time.microseconds)
      return message(out,"Generator start: time failure or overflow.\r\n");
    generator=(generator_t){.pin=pin,.state=RUNNING,.requested=count,
      .rate=rate,.period=period,.started=time.microseconds,.last=time.microseconds,
      .due=time.microseconds+period,.timing_valid=true};
  }
  if (new_epoch) work=(typeof(work)){.timing_valid=true};
  return message(out,input ? "MIDI receive verification: ARMED. Sender must finish and queues drain before stop.\r\n" :
      "MIDI transmit generator: STARTED (BE 67 VV); first due after one interval.\r\n");
}
console_command_result_t console_midi_work_command(const char *args,
    console_command_output_t out) {
  bool input=console_arg_word(&args,"verify");
  if (!input && !console_arg_word(&args,"generate")) return COMMAND_UNHANDLED;
  if (console_arg_word(&args,"start")) return start(args,input,out);
  if (console_arg_command(&args,"reset")) {
    if (input) verifier=(verifier_t){0};else generator=(generator_t){0};
    return message(out,"Policy reset; resource and service queues unchanged.\r\n");
  }
  if (console_arg_command(&args,"status"))
    return input ? verify_status(out) : generate_status(out);
  if (console_arg_command(&args,"stop")) {
    if (input) {
      if (verifier.running) {(void)verify_permission();verifier.running=false;}
      return verify_status(out);
    }
    if (generator.state==RUNNING && generate_permission()) {
      uint64_t now;
      if (generate_time(&now)) {generator.state=CANCELLED;}
    }
    return generate_status(out);
  }
  if (input && console_arg_word(&args,"drain")) {
    uint32_t limit=64;
    if (!console_arg_end(args) && (!console_arg_u32(&args,&limit) ||
        !limit || limit>64 || !console_arg_end(args))) goto usage;
    if (!verifier.running || verifier.automatic)
      return message(out,"Manual drain requires running MANUAL verification.\r\n");
    unsigned int n=verify_drain(limit);
    return formatted(out,"MIDI receive verification: drained %u.\r\n",n) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
  }
usage:
  return message(out,"Usage: midi port verify start ID|resource R COUNT [auto]; drain [1..64]|status|stop|reset; generate start ID|resource R COUNT RATE; status|stop|reset.\r\n");
}
