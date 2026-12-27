#include "process_limits.h"
#include "ipc_internal.h"
#include "el0_context.h"
#include "ipc_midi_codec.h"
#include "application_authority.h"
#include "observation_wire.h"
#include "syscall_abi.h"

ipc_result_t ipc_midi_io(unsigned int sender,uint64_t operation,
    const unsigned char *q,size_t length,unsigned char *reply,size_t capacity) {
  size_t expected=8,size;
  switch (operation) {
    case IPC_MIDI_READ:size=IPC_MIDI_EVENT_SIZE;break;
    case IPC_MIDI_WRITE:expected=16;size=IPC_MIDI_IO_SIZE;break;
    case IPC_MIDI_SYSEX_BEGIN:case IPC_MIDI_SESSION_RELEASE:size=IPC_MIDI_IO_SIZE;break;
    case IPC_MIDI_SYSEX_PAYLOAD:expected=16;size=IPC_MIDI_PAYLOAD_SIZE;break;
    case IPC_MIDI_SYSEX_END:case IPC_MIDI_SYSEX_CANCEL:
    case IPC_MIDI_SESSION_GET:case IPC_MIDI_SESSION_NEXT:size=IPC_MIDI_SESSION_SIZE;break;
    case IPC_MIDI_CLEANUP:expected=16;size=IPC_MIDI_CLEANUP_SIZE;break;
    case IPC_MIDI_RESOURCE_READINESS:size=IPC_MIDI_READINESS_SIZE;break;
    default:return (ipc_result_t){el0_context_application_claim(sender,NULL) ?
        SYSCALL_ENOSYS : SYSCALL_EACCES,0};
  }
  if ((operation == IPC_MIDI_CLEANUP || operation == IPC_MIDI_RESOURCE_READINESS) ?
      !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,sender) :
      !el0_context_application_claim(sender,NULL))
    return (ipc_result_t){SYSCALL_EACCES,0};
  if (!q || (operation == IPC_MIDI_SYSEX_PAYLOAD ?
      length<16 || length>256 || obs_get32(q+8)>IPC_MIDI_PAYLOAD_MAX ||
      length != 16+obs_get32(q+8) || obs_get32(q+12) : length != expected))
    return (ipc_result_t){SYSCALL_EINVAL,0};
  if (capacity<size) return (ipc_result_t){SYSCALL_ENOBUFS,0};
  uint64_t id=obs_get64(q),v[22]={0};uint32_t result=IPC_MIDI_OK;
  bool denied=false,valid=false;
  if (!id && operation != IPC_MIDI_SESSION_NEXT && operation != IPC_MIDI_CLEANUP)
    return (ipc_result_t){SYSCALL_EINVAL,0};
  if (operation == IPC_MIDI_RESOURCE_READINESS) {
    midi_readiness_info_t i;
    result=ipc_midi_resource_code(midi_resources_readiness(sender,id,&i,&denied,&valid));
    v[0]=i.resource;v[1]=i.port;v[2]=i.serial;v[3]=i.generation;
    v[4]=i.cable;v[5]=ipc_midi_direction_code(i.direction);v[6]=ipc_midi_resource_code(i.native_status);
    v[7]=i.ready;v[8]=i.duration_us;
  } else if (operation == IPC_MIDI_CLEANUP) {
    if (obs_get32(q)>=EL0_CONTEXT_COUNT || obs_get32(q+4) || !obs_get64(q+8))
      return (ipc_result_t){SYSCALL_EINVAL,0};
    midi_cleanup_info_t i;
    valid=midi_resources_cleanup_info(obs_get32(q),obs_get64(q+8),&i);
    if (!valid) result=IPC_MIDI_STALE;
    v[0]=i.context;v[1]=i.instance;v[2]=i.resources;v[3]=i.sessions;
    v[4]=i.blocked;v[5]=i.phase;v[6]=ipc_midi_resource_code(i.result);v[7]=i.duration_us;v[8]=i.attempts;
  } else if (operation == IPC_MIDI_READ) {
    midi_public_event_t i;
    result=ipc_midi_resource_code(midi_resources_read(sender,id,&i,&denied,&valid));
    v[0]=i.resource;
    v[1]=i.port;
    v[2]=i.serial;
    v[3]=i.generation;
    v[4]=i.cable;
    v[5]=i.event_valid;
    v[6]=i.event_valid ? ipc_midi_event_code(i.type) : 0;
    v[7]=i.status;
    v[8]=i.length;
    v[9]=i.data0;
    v[10]=i.data1;
    v[11]=i.byte;
    v[12]=i.retired;
    v[13]=i.duration_us;
    v[14]=i.retrieved_us;
  } else if (operation == IPC_MIDI_WRITE) {
    midi_short_message_t m={.length=q[8],.status=q[9],.data={q[10],q[11]}};
    if (!m.length || m.length>3 || obs_get32(q+12) ||
        (m.length<2 && m.data[0]) || (m.length<3 && m.data[1]))
      return (ipc_result_t){SYSCALL_EINVAL,0};
    uint64_t duration;
    result=ipc_midi_resource_code(midi_resources_write(sender,id,&m,&duration,&denied,&valid));
    v[0]=id;v[1]=result==IPC_MIDI_OK;v[2]=duration;
  } else if (operation == IPC_MIDI_SYSEX_BEGIN) {
    uint64_t session,duration;
    result=ipc_midi_resource_code(midi_sessions_begin(sender,id,&session,&duration,&denied));
    valid=result==IPC_MIDI_OK;
    v[0]=session;v[1]=id;v[2]=duration;
  } else if (operation == IPC_MIDI_SESSION_RELEASE) {
    result=ipc_midi_resource_code(midi_sessions_release(sender,id,&denied));
    valid=result==IPC_MIDI_OK;v[0]=id;
  } else {
    midi_public_session_t i={0};
    size_t accepted=0;
    if (operation == IPC_MIDI_SYSEX_PAYLOAD)
      result=ipc_midi_resource_code(midi_sessions_payload(sender,id,q+16,length-16,&accepted,&i,&denied,&valid));
    else if (operation == IPC_MIDI_SYSEX_END || operation == IPC_MIDI_SYSEX_CANCEL)
      result=ipc_midi_resource_code(midi_sessions_finish(sender,id,operation==IPC_MIDI_SYSEX_CANCEL,&i,&denied,&valid));
    else result=ipc_midi_resource_code(midi_sessions_inspect(sender,id,operation==IPC_MIDI_SESSION_NEXT,&i,&denied,&valid));
    if (operation == IPC_MIDI_SYSEX_PAYLOAD) {
      v[0]=i.id;v[1]=accepted;v[2]=ipc_midi_session_code(i.state);v[3]=ipc_midi_resource_code(i.native_status);v[4]=i.duration_us;
    } else {
      v[0]=i.id;
      v[1]=i.resource;
      v[2]=i.port;
      v[3]=i.serial;
      v[4]=i.generation;
      v[5]=i.cable;
      v[6]=ipc_midi_session_code(i.state);
      v[7]=ipc_midi_resource_code(i.native_status);
      v[8]=i.claim_present;
      v[9]=i.accepted_total;
      v[10]=i.accepted_saturated;
      v[11]=i.staged;
      v[12]=i.fragments;
      v[13]=ipc_midi_resource_code(i.last_result);
      v[14]=i.last_accepted;
      v[15]=i.duration_us;
      v[16]=i.created_us;
      v[17]=i.finished_us;
      v[18]=i.reclaim;
      v[19]=i.terminating;
      v[20]=ipc_midi_termination_code(i.termination);v[21]=ipc_midi_resource_code(i.termination_status);
    }
  }
  if (denied) return (ipc_result_t){SYSCALL_EACCES,0};
  memset(reply,0,size);
  obs_put64(reply,result | (uint64_t)valid<<32);
  if (valid) for (size_t n=0;n<(size-8)/8;n++) obs_put64(reply+8+8*n,v[n]);
  return (ipc_result_t){SYSCALL_OK,size};
}
