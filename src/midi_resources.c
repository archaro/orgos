#include "process_limits.h"
#include "midi_resources.h"
#include "midi_ports_internal.h"
#include "el0_context.h"
#include "midi_output.h"
#include "midi_input.h"
#include "usb_midi_rx.h"
#include "timer.h"
#include "mmu.h"
#include "syscall_abi.h"
#include <stddef.h>

typedef struct {
  uint64_t id, instance, open_us;
  unsigned int context;
  midi_resource_state_t state;
  midi_port_key_t original_key;
  midi_port_handle_t handle;
} midi_resource_t;
static midi_resource_t resources[MIDI_RESOURCE_CAPACITY];
typedef struct {
  uint64_t id, resource, instance, accepted, created_us, finished_us;
  unsigned int context;
  midi_session_state_t state;
  midi_resource_status_t last_result, termination_status;
  midi_session_termination_t termination;
  uint32_t last_accepted, fragments;
  uint64_t duration_us;
  bool reclaim, saturated;
  midi_port_sysex_t native;
} midi_session_t;
static midi_session_t sessions[MIDI_SESSION_CAPACITY];
static unsigned int session_cursor;
static midi_cleanup_info_t cleanup[EL0_CONTEXT_COUNT];
// One boot-unique namespace prevents resource/session numeric aliasing.
static uint64_t resource_serial;
static unsigned int reclaim_cursor;

midi_resource_status_t midi_resource_from_status(midi_status_t value) {
  switch (value) {
    case MIDI_STATUS_OK: return MIDI_RESOURCE_OK;
    case MIDI_STATUS_EMPTY: return MIDI_RESOURCE_EMPTY;
    case MIDI_STATUS_NOT_OPEN: return MIDI_RESOURCE_NOT_OPEN;
    case MIDI_STATUS_DISCONNECTED: return MIDI_RESOURCE_DISCONNECTED;
    case MIDI_STATUS_BUSY: return MIDI_RESOURCE_BUSY;
    case MIDI_STATUS_QUEUE_FULL: return MIDI_RESOURCE_QUEUE_FULL;
    case MIDI_STATUS_FAILED: return MIDI_RESOURCE_FAILED;
    case MIDI_STATUS_INVALID_ARGUMENT: return MIDI_RESOURCE_INVALID_ARGUMENT;
    case MIDI_STATUS_NOT_DEFINED: return MIDI_RESOURCE_NOT_DEFINED;
    case MIDI_STATUS_AMBIGUOUS: return MIDI_RESOURCE_AMBIGUOUS;
    case MIDI_STATUS_DATA_LOST: return MIDI_RESOURCE_DATA_LOST;
  }
  return MIDI_RESOURCE_FAILED;
}
static bool caller(unsigned int sender, uint64_t *instance) {
  process_ref_t claimed;
  if (!el0_context_application_claim(sender,&claimed)) return false;
  *instance=claimed.instance;
  return true;
}
static bool owned(const midi_resource_t *r, unsigned int context,
    uint64_t instance) {
  return r->id && r->context == context && r->instance == instance;
}
int64_t midi_resources_wait_enrol(process_ref_t process,uint64_t id) {
  process_ref_t claim;
  if (!el0_context_application_claim(process.slot,&claim) || claim.instance!=process.instance)
    return SYSCALL_EACCES;
  for (unsigned int n=0;n<MIDI_RESOURCE_CAPACITY;n++) {
    const midi_resource_t *r=&resources[n];
    if (!id || r->id!=id) continue;
    if (!owned(r,process.slot,process.instance)) return SYSCALL_EACCES;
    return r->state==MIDI_RESOURCE_STATE_ACTIVE && r->handle.direction==MIDI_PORT_IN ?
        SYSCALL_OK : SYSCALL_EINVAL;
  }
  return SYSCALL_EINVAL;
}
void midi_resources_wait_ready(process_ref_t process,uint64_t id,bool *ready,bool *failed) {
  *ready=false; *failed=true;
  if (!el0_context_live(process)) return;
  for (unsigned int n=0;n<MIDI_RESOURCE_CAPACITY;n++) {
    const midi_resource_t *r=&resources[n];
    if (!id || r->id!=id || !owned(r,process.slot,process.instance)) continue;
    if (r->state!=MIDI_RESOURCE_STATE_ACTIVE || r->handle.direction!=MIDI_PORT_IN) return;
    midi_status_t status=midi_port_readable(&r->handle);
    *ready=status==MIDI_STATUS_OK;
    *failed=status!=MIDI_STATUS_OK && status!=MIDI_STATUS_EMPTY;
    return;
  }
}
midi_resource_status_t midi_resources_open(unsigned int sender, uint32_t port,
    uint32_t serial, uint32_t generation, midi_resource_result_t *result) {
  *result = (midi_resource_result_t){0};
  uint64_t instance;
  if (!caller(sender, &instance)) return MIDI_RESOURCE_INVALID_ARGUMENT;
  unsigned int count = 0;
  midi_resource_t *free = NULL;
  for (unsigned int i = 0; i < MIDI_RESOURCE_CAPACITY; i++) {
    if (owned(&resources[i], sender, instance)) count++;
    if (!resources[i].id && !free) free = &resources[i];
  }
  if (count >= MIDI_RESOURCE_INSTANCE_CAPACITY) return MIDI_RESOURCE_INSTANCE_FULL;
  if (!free) return MIDI_RESOURCE_TABLE_FULL;
  if (resource_serial == UINT64_MAX) return MIDI_RESOURCE_ID_EXHAUSTED;
  midi_port_info_t definition;
  midi_status_t status = midi_port_get_info(port, &definition);
  if (status != MIDI_STATUS_OK) return midi_resource_from_status(status);
  if (!serial || definition.definition_serial != serial ||
      definition.generation != generation) return MIDI_RESOURCE_STALE;
  if (definition.state == MIDI_PORT_UNBOUND) return MIDI_RESOURCE_UNBOUND;
  if (definition.state == MIDI_PORT_AMBIGUOUS) return MIDI_RESOURCE_AMBIGUOUS;
  // Reserve capacity/identity before native acquisition. Foreground is serial;
  // no fallible publication follows a successful open, even if reply copy fails.
  midi_port_handle_t handle = {0};
  uint64_t began = timer_now_us();
  if (!midi_port_definition_retain(port,serial)) return MIDI_RESOURCE_STALE;
  status = midi_port_open(port, &handle);
  uint64_t elapsed = timer_now_us() - began;
  if (status != MIDI_STATUS_OK) {
    if (!midi_port_definition_release(port,serial)) return MIDI_RESOURCE_FAILED;
    return midi_resource_from_status(status);
  }
  *free = (midi_resource_t){.id=++resource_serial, .instance=instance,
    .context=sender, .state=MIDI_RESOURCE_STATE_ACTIVE,
    .original_key=definition.key, .handle=handle, .open_us=elapsed};
  *result = (midi_resource_result_t){free->id, port, elapsed};
  return MIDI_RESOURCE_OK;
}
static bool session_terminal(const midi_session_t *s) {
  return s->state == MIDI_SESSION_ENDED ||
      s->state == MIDI_SESSION_CANCELLED;
}
static bool session_owned(const midi_session_t *s,unsigned int context,
    uint64_t instance) {
  return s->id && s->context == context && s->instance == instance;
}
static bool session_blocks(uint64_t resource) {
  for (unsigned int i=0;i<MIDI_SESSION_CAPACITY;i++)
    if (sessions[i].id && sessions[i].resource == resource &&
        !session_terminal(&sessions[i])) return true;
  return false;
}
static midi_status_t release(midi_resource_t *r) {
  // Trusted original claims must resolve before the parent permission.
  if (session_blocks(r->id)) return MIDI_STATUS_BUSY;
  if (r->handle.direction == MIDI_PORT_OUT) {
    midi_output_info_t output;
    if (midi_output_get_info(r->handle.generation, &output) &&
        output.sysex_active && output.sysex_cable == r->handle.cable)
      return MIDI_STATUS_BUSY;
  }
  midi_status_t status = midi_port_close(&r->handle);
  if (status == MIDI_STATUS_OK ||
      (status == MIDI_STATUS_NOT_OPEN && !r->handle.active)) {
    if (!midi_port_definition_release(r->handle.port,
        r->handle.definition_serial)) return MIDI_STATUS_FAILED;
    *r = (midi_resource_t){0};
    return MIDI_STATUS_OK;
  }
  return status;
}
midi_resource_status_t midi_resources_close(unsigned int sender, uint64_t id,
    midi_resource_result_t *result, bool *denied) {
  *result = (midi_resource_result_t){0}; *denied = false;
  uint64_t instance;
  if (!caller(sender, &instance)) { *denied=true; return MIDI_RESOURCE_FAILED; }
  for (unsigned int i = 0; i < MIDI_RESOURCE_CAPACITY; i++) {
    midi_resource_t *r = &resources[i];
    if (!id || r->id != id) continue;
    if (!owned(r, sender, instance)) { *denied=true; return MIDI_RESOURCE_FAILED; }
    if (r->state != MIDI_RESOURCE_STATE_ACTIVE)
      return r->state == MIDI_RESOURCE_STATE_PENDING ? MIDI_RESOURCE_CLEANUP_PENDING :
          MIDI_RESOURCE_CLEANUP_BLOCKED;
    uint32_t port = r->handle.port;
    uint64_t began = timer_now_us();
    midi_status_t status = release(r);
    if (status == MIDI_STATUS_OK)
      *result = (midi_resource_result_t){id, port, timer_now_us()-began};
    return midi_resource_from_status(status);
  }
  return MIDI_RESOURCE_STALE;
}
midi_resource_status_t midi_resources_inspect(unsigned int sender, uint64_t id, bool next,
    midi_resource_info_t *info, bool *denied) {
  *info = (midi_resource_info_t){0}; *denied=false;
  uint64_t instance;
  if (!caller(sender, &instance)) { *denied=true; return MIDI_RESOURCE_FAILED; }
  midi_resource_t *selected = NULL;
  for (unsigned int i = 0; i < MIDI_RESOURCE_CAPACITY; i++) {
    midi_resource_t *r = &resources[i];
    if (next) {
      if (owned(r, sender, instance) && r->id > id &&
          (!selected || r->id < selected->id)) selected=r;
    } else if (id && r->id == id) {
      if (!owned(r, sender, instance)) { *denied=true; return MIDI_RESOURCE_FAILED; }
      selected=r; break;
    }
  }
  if (!selected) return next ? MIDI_RESOURCE_EMPTY : MIDI_RESOURCE_STALE;
  midi_resource_t *r = selected;
  uint64_t began = timer_now_us();
  midi_port_handle_info_t native;
  midi_status_t status = midi_port_get_handle_info(&r->handle, &native);
  if (status != MIDI_STATUS_OK) return midi_resource_from_status(status);
  midi_port_info_t current = {0};
  midi_status_t current_status = midi_port_get_info(r->handle.port, &current);
  *info = (midi_resource_info_t){.id=r->id, .port=r->handle.port,
    .serial=r->handle.definition_serial, .generation=r->handle.generation,
    .direction=r->original_key.direction,
    .cable=r->original_key.cable, .root=r->original_key.root_port,
    .hub=r->original_key.hub_port, .vendor=r->original_key.vendor_id,
    .product=r->original_key.product_id, .state=r->state,
    .native_status=midi_resource_from_status(native.status),
    .current_serial=current_status == MIDI_STATUS_OK ? current.definition_serial : 0,
    .current_generation=current_status == MIDI_STATUS_OK ? current.generation : 0,
    .current_binding=current_status == MIDI_STATUS_OK ?
      current.state : MIDI_PORT_UNBOUND,
    .retired_depth=native.retired_depth, .open_us=r->open_us};
  // Shared service queues/counters and other cables remain restricted.
  if (r->handle.direction == MIDI_PORT_IN && native.service_present) {
    info->queue_valid=1; info->queue_depth=native.cable_queue_depth;
    info->queue_capacity=native.cable_queue_capacity;
    info->queue_peak=native.cable_queue_peak;
    info->data_lost=native.cable_data_lost;
    info->overflow=native.cable_overflow_packets;
    info->dropped=native.cable_dropped_packets;
  }
  if (current_status == MIDI_STATUS_OK &&
      current.definition_serial == r->handle.definition_serial) {
    midi_port_lifecycle_info_t life;
    if (midi_port_lifecycle_get_info(r->handle.port,&life) == MIDI_STATUS_OK) {
      info->retirement_accounting_valid=1;
      info->definition_retired_dropped=life.retired_dropped;
      info->definition_retirement_missed=life.retirement_missed;
    }
  }
  info->inspect_us=timer_now_us()-began;
  return MIDI_RESOURCE_OK;
}
static midi_resource_t *resource_lookup(unsigned int sender,uint64_t id,
    bool *denied) {
  *denied=false;
  uint64_t instance;
  if (!caller(sender,&instance)) { *denied=true; return NULL; }
  for (unsigned int i=0;i<MIDI_RESOURCE_CAPACITY;i++) {
    midi_resource_t *r=&resources[i];
    if (!id || r->id != id) continue;
    if (!owned(r,sender,instance)) { *denied=true; return NULL; }
    return r;
  }
  return NULL;
}
static midi_session_t *session_lookup(unsigned int sender,uint64_t id,bool next,
    bool *denied) {
  *denied=false;
  uint64_t instance;
  if (!caller(sender,&instance)) { *denied=true; return NULL; }
  midi_session_t *found=NULL;
  for (unsigned int i=0;i<MIDI_SESSION_CAPACITY;i++) {
    midi_session_t *s=&sessions[i];
    if (next) {
      if (session_owned(s,sender,instance) && s->id > id &&
          (!found || s->id < found->id)) found=s;
    } else if (id && s->id == id) {
      if (!session_owned(s,sender,instance)) { *denied=true; return NULL; }
      return s;
    }
  }
  return found;
}
static void session_snapshot(midi_session_t *s,midi_public_session_t *info) {
  midi_port_sysex_info_t native;
  midi_status_t result=midi_port_sysex_get_info(&s->native,&native);
  bool known=result == MIDI_STATUS_OK;
  if (known && native.claim_present) s->fragments=native.fragments;
  *info=(midi_public_session_t){.id=s->id,.resource=s->resource,
    .port=s->native.port,.serial=s->native.definition_serial,
    .generation=s->native.generation,.cable=s->native.cable,.state=s->state,
    .native_status=midi_resource_from_status(known ? native.status : result),
    .claim_present=known && native.claim_present,.accepted_total=s->accepted,
    .accepted_saturated=s->saturated,.staged=known ? native.staged : 0,
    .fragments=s->fragments,.last_result=s->last_result,
    .last_accepted=s->last_accepted,.duration_us=s->duration_us,
    .created_us=s->created_us,.finished_us=s->finished_us,.reclaim=s->reclaim,
    .terminating=s->state == MIDI_SESSION_END_PENDING ||
      s->state == MIDI_SESSION_CANCEL_PENDING || s->state == MIDI_SESSION_BLOCKED,
    .termination=s->termination,.termination_status=s->termination_status};
}
midi_resource_status_t midi_resources_read(unsigned int sender,uint64_t id,
    midi_public_event_t *event,bool *denied,bool *valid) {
  *event=(midi_public_event_t){0}; *valid=false;
  midi_resource_t *r=resource_lookup(sender,id,denied);
  if (!r) return MIDI_RESOURCE_STALE;
  *valid=true;
  event->resource=id; event->port=r->handle.port;
  event->serial=r->handle.definition_serial; event->generation=r->handle.generation;
  event->cable=r->handle.cable;
  if (r->state != MIDI_RESOURCE_STATE_ACTIVE) return MIDI_RESOURCE_CLEANUP_PENDING;
  if (r->handle.direction != MIDI_PORT_IN) return MIDI_RESOURCE_INVALID_ARGUMENT;
  uint64_t began=timer_now_us();
  midi_port_handle_info_t before;
  midi_status_t result=midi_port_get_handle_info(&r->handle,&before);
  midi_port_event_t native;
  if (result == MIDI_STATUS_OK) result=midi_port_read(&r->handle,&native);
  event->duration_us=timer_now_us()-began;
  if (result != MIDI_STATUS_OK) return midi_resource_from_status(result);
  event->event_valid=1; event->generation=native.generation;
  event->retired=before.retired_depth != 0; event->retrieved_us=timer_now_us();
  switch (native.event.type) {
    case MIDI_STREAM_SHORT:
      event->type=MIDI_STREAM_SHORT; event->status=native.event.message.status;
      event->length=native.event.message.length;
      event->data0=event->length > 1 ? native.event.message.data[0] : 0;
      event->data1=event->length > 2 ? native.event.message.data[1] : 0; break;
    case MIDI_STREAM_SYSEX_BEGIN: event->type=MIDI_STREAM_SYSEX_BEGIN; break;
    case MIDI_STREAM_SYSEX_DATA: event->type=MIDI_STREAM_SYSEX_DATA;
      event->byte=native.event.byte; break;
    case MIDI_STREAM_SYSEX_END: event->type=MIDI_STREAM_SYSEX_END; break;
    case MIDI_STREAM_SYSEX_ABORT: event->type=MIDI_STREAM_SYSEX_ABORT;
      event->byte=native.event.byte; break;
  }
  return MIDI_RESOURCE_OK;
}
midi_resource_status_t midi_resources_write(unsigned int sender,uint64_t id,
    const midi_short_message_t *message,uint64_t *duration,bool *denied,bool *valid) {
  *valid=false; *duration=0;
  midi_resource_t *r=resource_lookup(sender,id,denied);
  if (!r) return MIDI_RESOURCE_STALE;
  *valid=true;
  if (r->state != MIDI_RESOURCE_STATE_ACTIVE) return MIDI_RESOURCE_CLEANUP_PENDING;
  uint64_t began=timer_now_us();
  midi_status_t result=midi_port_write(&r->handle,message);
  *duration=timer_now_us()-began;
  return midi_resource_from_status(result);
}
midi_resource_status_t midi_sessions_begin(unsigned int sender,uint64_t resource,
    uint64_t *id,uint64_t *duration,bool *denied) {
  *id=0; *duration=0;
  midi_resource_t *r=resource_lookup(sender,resource,denied);
  if (!r) return MIDI_RESOURCE_STALE;
  if (r->state != MIDI_RESOURCE_STATE_ACTIVE) return MIDI_RESOURCE_CLEANUP_PENDING;
  if (r->handle.direction != MIDI_PORT_OUT) return MIDI_RESOURCE_INVALID_ARGUMENT;
  unsigned int count=0;
  midi_session_t *free=NULL;
  for (unsigned int i=0;i<MIDI_SESSION_CAPACITY;i++) {
    if (session_owned(&sessions[i],r->context,r->instance)) count++;
    if (!sessions[i].id && !free) free=&sessions[i];
  }
  if (count >= MIDI_SESSION_INSTANCE_CAPACITY) return MIDI_RESOURCE_INSTANCE_FULL;
  if (!free) return MIDI_RESOURCE_TABLE_FULL;
  if (resource_serial == UINT64_MAX) return MIDI_RESOURCE_ID_EXHAUSTED;
  midi_port_sysex_t native={0};
  uint64_t began=timer_now_us();
  midi_status_t result=midi_port_sysex_begin(&r->handle,&native);
  *duration=timer_now_us()-began;
  if (result != MIDI_STATUS_OK) return midi_resource_from_status(result);
  *free=(midi_session_t){.id=++resource_serial,.resource=resource,
    .instance=r->instance,.context=r->context,.state=MIDI_SESSION_ACTIVE,
    .native=native,.duration_us=*duration,.created_us=timer_now_us()};
  *id=free->id;
  return MIDI_RESOURCE_OK;
}
midi_resource_status_t midi_sessions_payload(unsigned int sender,uint64_t id,
    const unsigned char *bytes,size_t count,size_t *accepted,
    midi_public_session_t *info,bool *denied,bool *valid) {
  *accepted=0; *info=(midi_public_session_t){0}; *valid=false;
  midi_session_t *s=session_lookup(sender,id,false,denied);
  if (!s) return MIDI_RESOURCE_STALE;
  *valid=true;
  midi_resource_status_t result;
  if (session_terminal(s)) result=MIDI_RESOURCE_NOT_OPEN;
  else if (s->state != MIDI_SESSION_ACTIVE || s->reclaim) result=MIDI_RESOURCE_BUSY;
  else {
    uint64_t began=timer_now_us();
    result=midi_resource_from_status(midi_port_sysex_write_bytes(&s->native,bytes,count,accepted));
    s->duration_us=timer_now_us()-began;
    if (UINT64_MAX-s->accepted < *accepted) {s->accepted=UINT64_MAX;s->saturated=true;}
    else s->accepted+=*accepted;
    s->last_result=result;s->last_accepted=*accepted;
  }
  session_snapshot(s,info);
  return result;
}
static midi_resource_status_t session_finish(midi_session_t *s,bool cancel) {
  if (session_terminal(s)) return cancel && s->state == MIDI_SESSION_CANCELLED ?
      MIDI_RESOURCE_OK : MIDI_RESOURCE_NOT_OPEN;
  if (!cancel && (s->state == MIDI_SESSION_CANCEL_PENDING ||
      s->state == MIDI_SESSION_BLOCKED)) return MIDI_RESOURCE_BUSY;
  midi_public_session_t before;
  session_snapshot(s,&before); // Preserve fragment evidence before releasing claim.
  midi_output_info_t output={0};
  bool output_known=midi_output_get_info(s->native.generation,&output);
  s->termination_status=before.native_status;
  uint64_t began=timer_now_us();
  midi_resource_status_t result=midi_resource_from_status(cancel ?
    midi_port_sysex_cancel(&s->native) : midi_port_sysex_end(&s->native));
  s->duration_us=timer_now_us()-began;
  if (result==MIDI_RESOURCE_OK && s->native.active) result=MIDI_RESOURCE_FAILED;
  s->last_result=result; s->last_accepted=0;
  if (result == MIDI_RESOURCE_OK && !s->native.active) {
    s->state=cancel ? MIDI_SESSION_CANCELLED : MIDI_SESSION_ENDED;
    s->finished_us=timer_now_us();
    s->termination=!cancel ? MIDI_SESSION_TERMINATION_END :
      !before.claim_present ? MIDI_SESSION_TERMINATION_CLAIM_ABSENT :
      !output_known || output.state!=MIDI_OUTPUT_RUNNING ? MIDI_SESSION_TERMINATION_CANCEL_OFFLINE :
      before.fragments ? MIDI_SESSION_TERMINATION_CANCEL_EOX : MIDI_SESSION_TERMINATION_CANCEL_STAGING;
  } else if (result == MIDI_RESOURCE_QUEUE_FULL || result == MIDI_RESOURCE_BUSY) {
    s->state=cancel ? MIDI_SESSION_CANCEL_PENDING : MIDI_SESSION_END_PENDING;
  } else {s->state=MIDI_SESSION_BLOCKED;}
  return result;
}
midi_resource_status_t midi_sessions_finish(unsigned int sender,uint64_t id,bool cancel,
    midi_public_session_t *info,bool *denied,bool *valid) {
  *info=(midi_public_session_t){0};*valid=false;
  midi_session_t *s=session_lookup(sender,id,false,denied);
  if (!s) return MIDI_RESOURCE_STALE;
  *valid=true;
  midi_resource_status_t result=session_finish(s,cancel);
  session_snapshot(s,info);
  return result;
}
midi_resource_status_t midi_sessions_inspect(unsigned int sender,uint64_t id,bool next,
    midi_public_session_t *info,bool *denied,bool *valid) {
  *info=(midi_public_session_t){0};*valid=false;
  midi_session_t *s=session_lookup(sender,id,next,denied);
  if (!s) return next ? MIDI_RESOURCE_EMPTY : MIDI_RESOURCE_STALE;
  *valid=true;session_snapshot(s,info);return MIDI_RESOURCE_OK;
}
midi_resource_status_t midi_sessions_release(unsigned int sender,uint64_t id,bool *denied) {
  midi_session_t *s=session_lookup(sender,id,false,denied);
  if (!s) return MIDI_RESOURCE_STALE;
  if (!session_terminal(s)) return MIDI_RESOURCE_BUSY;
  *s=(midi_session_t){0};return MIDI_RESOURCE_OK;
}
static void cleanup_record(unsigned int context,uint64_t instance,
    uint64_t phase,midi_resource_status_t result,uint64_t duration) {
  if (context >= EL0_CONTEXT_COUNT) return;
  midi_cleanup_info_t *i=&cleanup[context];
  if (i->instance != instance) *i=(midi_cleanup_info_t){.context=context,.instance=instance};
  i->phase=phase;i->result=result;i->duration_us=duration;
  if (i->attempts != UINT64_MAX) i->attempts++;
}
bool midi_resources_cleanup_info(unsigned int context,uint64_t instance,
    midi_cleanup_info_t *info) {
  *info=(midi_cleanup_info_t){0};
  el0_context_info_t owner;
  if (context>=EL0_CONTEXT_COUNT || !instance || !el0_context_get_info(context,&owner) || owner.instance != instance)
    return false;
  if (cleanup[context].instance == instance) *info=cleanup[context];
  info->context=context;info->instance=instance;
  for (unsigned int i=0;i<MIDI_RESOURCE_CAPACITY;i++)
    if (owned(&resources[i],context,instance)) {
      info->resources++;
      if (resources[i].state == MIDI_RESOURCE_STATE_BLOCKED) info->blocked++;
    }
  for (unsigned int i=0;i<MIDI_SESSION_CAPACITY;i++)
    if (session_owned(&sessions[i],context,instance) && !session_terminal(&sessions[i])) {
      info->sessions++;
      if (sessions[i].state == MIDI_SESSION_BLOCKED) info->blocked++;
    }
  return true;
}
void midi_resources_revoke(unsigned int context, uint64_t instance) {
  for (unsigned int i=0;i<MIDI_SESSION_CAPACITY;i++) {
    midi_session_t *s=&sessions[i];
    if (!session_owned(s,context,instance)) continue;
    if (session_terminal(s)) *s=(midi_session_t){0};
    else {s->reclaim=true; if (s->state != MIDI_SESSION_BLOCKED)
      s->state=MIDI_SESSION_CANCEL_PENDING;}
  }
  for (unsigned int i = 0; i < MIDI_RESOURCE_CAPACITY; i++)
    if (owned(&resources[i], context, instance) &&
        resources[i].state == MIDI_RESOURCE_STATE_ACTIVE)
      resources[i].state = MIDI_RESOURCE_STATE_PENDING;
}
instance_reclaim_state_t midi_resources_status(unsigned int context,
    uint64_t instance) {
  instance_reclaim_state_t result = INSTANCE_RECLAIM_COMPLETE;
  for (unsigned int i=0;i<MIDI_SESSION_CAPACITY;i++) {
    midi_session_t *s=&sessions[i];
    if (!session_owned(s,context,instance) || session_terminal(s)) continue;
    if (s->state == MIDI_SESSION_BLOCKED) return INSTANCE_RECLAIM_BLOCKED;
    result=INSTANCE_RECLAIM_PENDING;
  }
  for (unsigned int i = 0; i < MIDI_RESOURCE_CAPACITY; i++) {
    if (!owned(&resources[i], context, instance)) continue;
    if (resources[i].state == MIDI_RESOURCE_STATE_BLOCKED)
      return INSTANCE_RECLAIM_BLOCKED;
    result = INSTANCE_RECLAIM_PENDING;
  }
  return result;
}
void midi_resources_step(void) {
  if (!el0_context_foreground_quiescent()) return;
  // Defensive reconciliation detects invalidated instances without granting
  // them a chance to operate; revoke alone never calls a native owner.
  for (unsigned int i = 0; i < MIDI_RESOURCE_CAPACITY; i++) {
    midi_resource_t *r = &resources[i];
    if (r->id && !el0_context_instance_live(r->context, r->instance) &&
        r->state == MIDI_RESOURCE_STATE_ACTIVE) r->state=MIDI_RESOURCE_STATE_PENDING;
  }
  for (unsigned int i=0;i<MIDI_SESSION_CAPACITY;i++) {
    midi_session_t *s=&sessions[i];
    if (!s->id || el0_context_instance_live(s->context,s->instance)) continue;
    if (session_terminal(s)) *s=(midi_session_t){0};
    else {s->reclaim=true; if (s->state != MIDI_SESSION_BLOCKED)
      s->state=MIDI_SESSION_CANCEL_PENDING;}
  }
  bool pending=false;
  for (unsigned int i=0;i<MIDI_SESSION_CAPACITY;i++)
    if (sessions[i].id && sessions[i].reclaim) pending=true;
  for (unsigned int i=0;i<MIDI_RESOURCE_CAPACITY;i++)
    if (resources[i].id && resources[i].state != MIDI_RESOURCE_STATE_ACTIVE)
      pending=true;
  if (!pending) return;
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  if (!idle || mmu_current_root() != idle->root_physical || !mmu_kernel_valid())
    return;
  for (unsigned int n=0;n<MIDI_SESSION_CAPACITY;n++) {
    unsigned int i=(session_cursor+n)%MIDI_SESSION_CAPACITY;
    midi_session_t *s=&sessions[i];
    if (!s->id || !s->reclaim) continue;
    session_cursor=(i+1)%MIDI_SESSION_CAPACITY;
    uint64_t began=timer_now_us();
    midi_resource_status_t result=session_finish(s,true);
    cleanup_record(s->context,s->instance,1,result,timer_now_us()-began);
    if (session_terminal(s)) *s=(midi_session_t){0};
    break;
  }
  for (unsigned int n = 0; n < MIDI_RESOURCE_CAPACITY; n++) {
    unsigned int i = (reclaim_cursor+n) % MIDI_RESOURCE_CAPACITY;
    midi_resource_t *r = &resources[i];
    if (!r->id || r->state == MIDI_RESOURCE_STATE_ACTIVE) continue;
    reclaim_cursor=(i+1) % MIDI_RESOURCE_CAPACITY;
    unsigned int context=r->context; uint64_t instance=r->instance;
    uint64_t began=timer_now_us();
    midi_status_t status = release(r);
    // Keep a cancellation failure as the visible reason while it gates close.
    bool cancellation_pending=false;
    for (unsigned int j=0;j<MIDI_SESSION_CAPACITY;j++)
      if (session_owned(&sessions[j],context,instance) && !session_terminal(&sessions[j]))
        cancellation_pending=true;
    if (!cancellation_pending || cleanup[context].instance != instance ||
        cleanup[context].phase != 1 || cleanup[context].result == MIDI_RESOURCE_OK)
      cleanup_record(context,instance,2,midi_resource_from_status(status),timer_now_us()-began);
    if (status != MIDI_STATUS_OK)
      r->state = status == MIDI_STATUS_BUSY || status == MIDI_STATUS_QUEUE_FULL ?
          MIDI_RESOURCE_STATE_PENDING : MIDI_RESOURCE_STATE_BLOCKED;
    return; // At most one native release per reconciliation call.
  }
}

midi_resource_status_t midi_resources_readiness(unsigned int sender, uint64_t id,
    midi_readiness_info_t *info, bool *denied, bool *valid) {
  *info = (midi_readiness_info_t){0};
  *valid = false;
  midi_resource_t *r = resource_lookup(sender, id, denied);
  if (!r) return MIDI_RESOURCE_STALE;
  *valid = true;
  uint64_t began = timer_now_us();
  *info = (midi_readiness_info_t){.resource=id, .port=r->handle.port,
    .serial=r->handle.definition_serial, .generation=r->handle.generation,
    .cable=r->handle.cable, .direction=r->handle.direction};
  midi_port_handle_info_t handle;
  midi_status_t status = midi_port_get_handle_info(&r->handle, &handle);
  if (status == MIDI_STATUS_OK) status = handle.status;
  info->native_status = midi_resource_from_status(status);
  if (r->state != MIDI_RESOURCE_STATE_ACTIVE) {
    info->native_status = r->state==MIDI_RESOURCE_STATE_BLOCKED ?
        MIDI_RESOURCE_CLEANUP_BLOCKED : MIDI_RESOURCE_CLEANUP_PENDING;
  } else if (status == MIDI_STATUS_OK && r->handle.direction == MIDI_PORT_IN) {
    midi_port_info_t port;
    midi_port_lifecycle_info_t life;
    static midi_input_info_t input; // Large native device-wide observation.
    usb_midi_rx_info_t rx;
    bool known = midi_port_get_info(r->handle.port, &port) == MIDI_STATUS_OK &&
        midi_port_lifecycle_get_info(r->handle.port, &life) == MIDI_STATUS_OK &&
        midi_input_get_info(r->handle.generation, &input) &&
        usb_midi_rx_get_info(r->handle.generation, &rx);
    if (!known) info->native_status = MIDI_RESOURCE_FAILED;
    else info->ready = port.state == MIDI_PORT_BOUND &&
        port.definition_serial == r->handle.definition_serial &&
        port.generation == r->handle.generation &&
        life.opened_generation == port.generation && input.attached &&
        !input.queue_depth && !input.pending_aborts && !life.retired_depth &&
        !rx.queue_depth && !rx.staged;
  } else if (status == MIDI_STATUS_OK) {
    info->ready = !handle.sysex_active && !handle.service_queue_depth &&
        !handle.service_in_flight;
  }
  info->duration_us = timer_now_us() - began;
  return MIDI_RESOURCE_OK;
}
