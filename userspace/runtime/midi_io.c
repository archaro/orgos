#include <orgos/midi.h>
#include "observation_internal.h"

static uint64_t get64(const unsigned char *p) {
  uint64_t value=0;
  for (unsigned int n=0;n<8;n++) value|=(uint64_t)p[n]<<(8*n);
  return value;
}
// Valid means an owned association was found, even for native backpressure.
static orgos_observation_call_t call(uint64_t op,const unsigned char *q,
    size_t length,size_t fields,const uint64_t *limits,uint64_t *values,
    uint32_t *result,bool *valid) {
  unsigned char reply[IPC_MIDI_SESSION_SIZE];size_t size=8+8*fields;
  orgos_ipc_result_t r=orgos_ipc_call(IPC_ENDPOINT_MIDI,op,q,length,reply,size);
  if (r.status>SYSCALL_OK || r.status<SYSCALL_ENOBUFS ||
      (r.status && r.length) || (!r.status && r.length!=size)) return observation_bad();
  if (r.status) return (orgos_observation_call_t){r.status,false};
  uint64_t header=get64(reply),present=header>>32;
  if ((uint32_t)header>IPC_MIDI_UNBOUND || present>1) return observation_bad();
  for (size_t n=0;n<fields;n++) {
    values[n]=get64(reply+8+8*n);
    if (values[n]>limits[n] || (!present && values[n])) return observation_bad();
  }
  *result=(uint32_t)header;*valid=present!=0;
  if (!present && *result==IPC_MIDI_OK) return observation_bad();
  return (orgos_observation_call_t){SYSCALL_OK,false};
}
orgos_midi_event_result_t orgos_midi_read(uint64_t id) {
  orgos_midi_event_result_t r={0};unsigned char q[8];uint64_t v[15]={0};
  static const uint64_t limits[]={UINT64_MAX,32,UINT32_MAX,UINT32_MAX,15,1,5,
    255,3,127,127,255,1,UINT64_MAX,UINT64_MAX};
  observation_put64(q,id);r.call=call(IPC_MIDI_READ,q,8,15,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  r.info.resource=v[0];
  r.info.port=v[1];
  r.info.serial=v[2];
  r.info.generation=v[3];
  r.info.cable=v[4];
  r.info.event_valid=v[5];
  r.info.type=v[6];
  r.info.status=v[7];
  r.info.length=v[8];
  r.info.data0=v[9];
  r.info.data1=v[10];
  r.info.byte=v[11];
  r.info.retired=v[12];
  r.info.duration_us=v[13];
  r.info.retrieved_us=v[14];
  if (!id || v[0]!=id || !v[1] || !v[2] || !v[3] || v[5]!=(r.result==IPC_MIDI_OK) ||
      (!v[5] && (v[6]||v[7]||v[8]||v[9]||v[10]||v[11]||v[12]||v[14])) ||
      (v[5] && (!v[6] || (v[6]==IPC_MIDI_EVENT_SHORT ?
       !v[8] || v[7]<128 || v[11] || (v[8]<2 && v[9]) || (v[8]<3 && v[10]) :
       v[7]||v[8]||v[9]||v[10] ||
       (v[6]!=IPC_MIDI_EVENT_SYSEX_DATA && v[6]!=IPC_MIDI_EVENT_SYSEX_ABORT && v[11]) ||
       (v[6]==IPC_MIDI_EVENT_SYSEX_DATA && v[11]>127)))))
    return (orgos_midi_event_result_t){.call=observation_bad()};
  return r;
}
static orgos_midi_io_result_t io(uint64_t op,const unsigned char *q,size_t length) {
  orgos_midi_io_result_t r={0};uint64_t v[3]={0};
  static const uint64_t limits[]={UINT64_MAX,UINT64_MAX,UINT64_MAX};
  r.call=call(op,q,length,3,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  uint64_t id=get64(q);
  if (!id || !v[0] || (op==IPC_MIDI_SYSEX_BEGIN ?
      r.result!=IPC_MIDI_OK || v[1]!=id || v[0]==id :
      v[0]!=id || (op==IPC_MIDI_WRITE ? v[1]!=(r.result==IPC_MIDI_OK) :
      r.result!=IPC_MIDI_OK || v[1] || v[2])))
    return (orgos_midi_io_result_t){.call=observation_bad()};
  r.id=v[0];r.resource=op==IPC_MIDI_SYSEX_BEGIN ? v[1] : op==IPC_MIDI_WRITE ? v[0] : 0;
  r.accepted=op==IPC_MIDI_WRITE && v[1];r.duration_us=v[2];return r;
}
orgos_midi_io_result_t orgos_midi_write(uint64_t id,uint8_t status,
    uint8_t length,uint8_t data0,uint8_t data1) {
  unsigned char q[16]={0};observation_put64(q,id);
  q[8]=length;q[9]=status;q[10]=data0;q[11]=data1;
  return io(IPC_MIDI_WRITE,q,sizeof(q));
}
orgos_midi_io_result_t orgos_midi_sysex_begin(uint64_t id) {
  unsigned char q[8];observation_put64(q,id);return io(IPC_MIDI_SYSEX_BEGIN,q,8);
}
orgos_midi_io_result_t orgos_midi_session_release(uint64_t id) {
  unsigned char q[8];observation_put64(q,id);return io(IPC_MIDI_SESSION_RELEASE,q,8);
}
static orgos_midi_session_result_t session(uint64_t op,uint64_t id) {
  orgos_midi_session_result_t r={0};uint64_t v[22]={0};
  static const uint64_t limits[]={UINT64_MAX,UINT64_MAX,32,UINT32_MAX,UINT32_MAX,15,6,
    10,1,UINT64_MAX,1,2,UINT32_MAX,17,IPC_MIDI_PAYLOAD_MAX,UINT64_MAX,
    UINT64_MAX,UINT64_MAX,1,1,5,10};
  unsigned char q[8];observation_put64(q,id);
  r.call=call(op,q,8,22,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  r.info.id=v[0];
  r.info.resource=v[1];
  r.info.port=v[2];
  r.info.serial=v[3];
  r.info.generation=v[4];
  r.info.cable=v[5];
  r.info.state=v[6];
  r.info.native_status=v[7];
  r.info.claim_present=v[8];
  r.info.accepted_total=v[9];
  r.info.accepted_saturated=v[10];
  r.info.staged=v[11];
  r.info.fragments=v[12];
  r.info.last_result=v[13];
  r.info.last_accepted=v[14];
  r.info.duration_us=v[15];
  r.info.created_us=v[16];
  r.info.finished_us=v[17];
  r.info.reclaim=v[18];
  r.info.terminating=v[19];r.info.termination=v[20];r.info.termination_status=v[21];
  if (!v[0] || !v[1] || v[0]==v[1] || !v[2] || !v[3] || !v[4] || !v[6] ||
      (op==IPC_MIDI_SESSION_NEXT ? v[0]<=id : v[0]!=id) ||
      (!v[8] && v[11]) ||
      ((v[6]==IPC_MIDI_SESSION_ENDED || v[6]==IPC_MIDI_SESSION_CANCELLED) != (v[20]!=0)) ||
      ((v[6]==IPC_MIDI_SESSION_ENDED || v[6]==IPC_MIDI_SESSION_CANCELLED) && (v[8]||v[19])) ||
      v[19]!=(v[6]==IPC_MIDI_SESSION_END_PENDING || v[6]==IPC_MIDI_SESSION_CANCEL_PENDING ||
                v[6]==IPC_MIDI_SESSION_BLOCKED))
    return (orgos_midi_session_result_t){.call=observation_bad()};
  return r;
}
orgos_midi_session_result_t orgos_midi_sysex_end(uint64_t id) {return session(IPC_MIDI_SYSEX_END,id);}
orgos_midi_session_result_t orgos_midi_sysex_cancel(uint64_t id) {return session(IPC_MIDI_SYSEX_CANCEL,id);}
orgos_midi_session_result_t orgos_midi_session_get(uint64_t id) {return session(IPC_MIDI_SESSION_GET,id);}
orgos_midi_session_result_t orgos_midi_session_next(uint64_t after) {return session(IPC_MIDI_SESSION_NEXT,after);}
orgos_midi_payload_result_t orgos_midi_sysex_payload(uint64_t id,const uint8_t *bytes,size_t count) {
  orgos_midi_payload_result_t r={0};
  if (count>IPC_MIDI_PAYLOAD_MAX || (!bytes && count)) {
    r.call.status=SYSCALL_EINVAL;return r;
  }
  unsigned char q[256]={0};observation_put64(q,id);observation_put32(q+8,count);
  for (size_t n=0;n<count;n++) q[16+n]=bytes[n];
  uint64_t v[5]={0};static const uint64_t limits[]={UINT64_MAX,240,6,10,UINT64_MAX};
  r.call=call(IPC_MIDI_SYSEX_PAYLOAD,q,16+count,5,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  if (!id || v[0]!=id || !v[2] || v[1]>count ||
      (r.result==IPC_MIDI_OK && v[1]!=count) ||
      (v[1] && r.result!=IPC_MIDI_OK && r.result!=IPC_MIDI_QUEUE_FULL && r.result!=IPC_MIDI_FAILED && r.result!=IPC_MIDI_DISCONNECTED))
    return (orgos_midi_payload_result_t){.call=observation_bad()};
  r.session=v[0];r.accepted=v[1];r.state=v[2];r.native_status=v[3];r.duration_us=v[4];return r;
}
orgos_midi_cleanup_result_t orgos_midi_cleanup(uint32_t context,uint64_t instance) {
  orgos_midi_cleanup_result_t r={0};uint64_t v[9]={0};
  unsigned char q[16]={0};observation_put32(q,context);observation_put64(q+8,instance);
  static const uint64_t limits[]={UINT32_MAX,UINT64_MAX,32,32,64,2,17,UINT64_MAX,UINT64_MAX};
  r.call=call(IPC_MIDI_CLEANUP,q,16,9,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  if (v[0]!=context || !instance || v[1]!=instance)
    return (orgos_midi_cleanup_result_t){.call=observation_bad()};
  r.info=(orgos_midi_cleanup_t){v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8]};return r;
}

orgos_midi_readiness_result_t orgos_midi_resource_readiness(uint64_t id) {
  orgos_midi_readiness_result_t r={0};uint64_t v[9]={0};
  unsigned char q[8];observation_put64(q,id);
  static const uint64_t limits[]={UINT64_MAX,32,UINT32_MAX,UINT32_MAX,15,1,
    IPC_MIDI_UNBOUND,1,UINT64_MAX};
  r.call=call(IPC_MIDI_RESOURCE_READINESS,q,8,9,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  if (r.result!=IPC_MIDI_OK || !id || v[0]!=id || !v[1] || !v[2] || !v[3] ||
      (v[7] && v[6]!=IPC_MIDI_OK))
    return (orgos_midi_readiness_result_t){.call=observation_bad()};
  r.info=(orgos_midi_readiness_t){v[0],v[1],v[2],v[3],v[4],v[5],v[6],v[7],v[8]};
  return r;
}
