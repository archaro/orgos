#include <orgos/midi.h>
#include "observation_internal.h"

static uint64_t get64(const unsigned char *p) {
  uint64_t value=0;
  for (unsigned int n=0; n<8; n++) value |= (uint64_t)p[n] << (8*n);
  return value;
}
static orgos_observation_call_t call(uint64_t op, const unsigned char *q,
    size_t length, size_t fields, const uint64_t *limits, uint64_t *values,
    uint32_t *result, bool *valid) {
  unsigned char reply[IPC_MIDI_RESOURCE_SIZE];
  size_t size=8+8*fields;
  orgos_ipc_result_t r=orgos_ipc_call(IPC_ENDPOINT_MIDI, op, q, length, reply, size);
  if (r.status > SYSCALL_OK || r.status < SYSCALL_ENOBUFS ||
      (r.status && r.length) || (!r.status && r.length != size)) return observation_bad();
  if (r.status) return (orgos_observation_call_t){r.status, false};
  uint64_t header=get64(reply);
  uint32_t status=(uint32_t)header;
  uint64_t present=header >> 32;
  if (status > IPC_MIDI_UNBOUND || present > 1 ||
      present != (status == IPC_MIDI_OK)) return observation_bad();
  for (size_t n=0; n<fields; n++) {
    values[n]=get64(reply+8+n*8);
    if (values[n] > limits[n] || (!present && values[n])) return observation_bad();
  }
  *result=status; *valid=present != 0;
  return (orgos_observation_call_t){SYSCALL_OK, false};
}
static orgos_midi_definition_result_t definition(uint64_t op,
    const unsigned char *q, size_t length, uint32_t id, uint32_t serial) {
  orgos_midi_definition_result_t r={0};
  uint64_t v[15]={0};
  static const uint64_t limits[]={32,UINT32_MAX,1,255,255,65535,65535,15,
    2,UINT32_MAX,1,8,UINT64_MAX,8,UINT64_MAX};
  r.call=call(op,q,length,15,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  r.info.id=v[0];
  r.info.serial=v[1];
  r.info.direction=v[2];
  r.info.root=v[3];
  r.info.hub=v[4];
  r.info.vendor=v[5];
  r.info.product=v[6];
  r.info.cable=v[7];
  r.info.binding=v[8];
  r.info.generation=v[9];
  r.info.bound=v[10];
  r.info.pending_changes=v[11];
  r.info.changes_dropped=v[12];
  r.info.change_capacity=v[13];
  r.info.duration_us=v[14];
  if (!v[0] || !v[1] || !v[3] || !v[4] ||
      (op == IPC_MIDI_DEFINITION_NEXT ? v[0] <= id : v[0] != id) ||
      (serial && v[1] != serial) || v[10] != (v[8] == IPC_MIDI_BINDING_BOUND) ||
      ((v[8] == IPC_MIDI_BINDING_BOUND) != (v[9] != 0)) || v[13] != 8)
    return (orgos_midi_definition_result_t){.call=observation_bad()};
  return r;
}
orgos_midi_definition_result_t orgos_midi_definition_next(uint32_t after) {
  unsigned char q[8]={0}; observation_put32(q,after);
  return definition(IPC_MIDI_DEFINITION_NEXT,q,sizeof(q),after,0);
}
orgos_midi_definition_result_t orgos_midi_definition_get(uint32_t id, uint32_t serial) {
  unsigned char q[8]; observation_put32(q,id);observation_put32(q+4,serial);
  return definition(IPC_MIDI_DEFINITION_GET,q,sizeof(q),id,serial);
}
orgos_midi_definition_result_t orgos_midi_define(uint32_t id, uint32_t serial,
    const orgos_midi_key_t *key) {
  if (!key) return (orgos_midi_definition_result_t){.call={SYSCALL_EINVAL,false}};
  unsigned char q[32]; observation_put32(q,id);observation_put32(q+4,serial);
  observation_put32(q+8,key->root);observation_put32(q+12,key->hub);
  observation_put32(q+16,key->vendor);observation_put32(q+20,key->product);
  observation_put32(q+24,key->cable);observation_put32(q+28,key->direction);
  return definition(IPC_MIDI_DEFINE_KEY,q,sizeof(q),id,serial);
}
orgos_midi_definition_result_t orgos_midi_bind(uint32_t id, uint32_t serial,
    uint32_t generation, uint32_t cable, uint32_t direction) {
  unsigned char q[24]={0}; observation_put32(q,id);observation_put32(q+4,serial);
  observation_put32(q+8,generation);observation_put32(q+12,cable);
  observation_put32(q+16,direction);
  return definition(IPC_MIDI_BIND_GENERATION,q,sizeof(q),id,serial);
}
static orgos_midi_mutation_result_t mutation(uint64_t op,
    const unsigned char *q, size_t length) {
  orgos_midi_mutation_result_t r={0}; uint64_t v[3]={0};
  static const uint64_t limits[]={UINT64_MAX,UINT32_MAX,UINT64_MAX};
  r.call=call(op,q,length,3,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  uint64_t id=get64(q);
  if (!v[0] || !v[1] ||
      (op == IPC_MIDI_CLOSE && (v[0] != id || v[1] > 32)) ||
      (op == IPC_MIDI_OPEN && (v[1] != (uint32_t)id || v[1] > 32)) ||
      (op == IPC_MIDI_REMOVE_DEFINITION &&
       (v[0] != (uint32_t)id || v[1] != id >> 32)))
    return (orgos_midi_mutation_result_t){.call=observation_bad()};
  r.id=v[0];r.port=op == IPC_MIDI_REMOVE_DEFINITION ? v[0] : v[1];
  r.serial=op == IPC_MIDI_REMOVE_DEFINITION ? v[1] : 0;
  r.duration_us=v[2];return r;
}
orgos_midi_mutation_result_t orgos_midi_remove(uint32_t id, uint32_t serial) {
  unsigned char q[8];observation_put32(q,id);observation_put32(q+4,serial);
  return mutation(IPC_MIDI_REMOVE_DEFINITION,q,sizeof(q));
}
orgos_midi_mutation_result_t orgos_midi_open(uint32_t id, uint32_t serial, uint32_t generation) {
  unsigned char q[16]={0};observation_put32(q,id);observation_put32(q+4,serial);
  observation_put32(q+8,generation);return mutation(IPC_MIDI_OPEN,q,sizeof(q));
}
orgos_midi_mutation_result_t orgos_midi_close(uint64_t id) {
  unsigned char q[8];observation_put64(q,id);return mutation(IPC_MIDI_CLOSE,q,sizeof(q));
}
static orgos_midi_resource_result_t resource(uint64_t op,uint64_t id) {
  orgos_midi_resource_result_t r={0}; uint64_t v[28]={0};
  static const uint64_t limits[]={UINT64_MAX,32,UINT32_MAX,UINT32_MAX,1,15,
    255,255,65535,65535,3,10,UINT32_MAX,UINT32_MAX,2,UINT32_MAX,1,
    UINT32_MAX,UINT32_MAX,UINT32_MAX,1,UINT64_MAX,UINT64_MAX,UINT64_MAX,UINT64_MAX,
    1,UINT64_MAX,UINT64_MAX};
  unsigned char q[8];observation_put64(q,id);
  r.call=call(op,q,sizeof(q),28,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  r.info.id=v[0];
  r.info.port=v[1];
  r.info.serial=v[2];
  r.info.generation=v[3];
  r.info.direction=v[4];
  r.info.cable=v[5];
  r.info.root=v[6];
  r.info.hub=v[7];
  r.info.vendor=v[8];
  r.info.product=v[9];
  r.info.state=v[10];
  r.info.native_status=v[11];
  r.info.current_serial=v[12];
  r.info.current_generation=v[13];
  r.info.current_binding=v[14];
  r.info.retired_depth=v[15];
  r.info.queue_valid=v[16];
  r.info.queue_depth=v[17];
  r.info.queue_capacity=v[18];
  r.info.queue_peak=v[19];
  r.info.data_lost=v[20];
  r.info.overflow=v[21];
  r.info.dropped=v[22];
  r.info.open_us=v[23];
  r.info.inspect_us=v[24];
  r.info.retirement_accounting_valid=v[25];
  r.info.definition_retired_dropped=v[26];
  r.info.definition_retirement_missed=v[27];
  if (!v[0] || !v[1] || !v[2] || !v[3] || !v[6] || !v[7] || !v[10] ||
      (op == IPC_MIDI_RESOURCE_NEXT ? v[0] <= id : v[0] != id) ||
      (!v[12] && (v[13] || v[14])) ||
      ((v[14] == IPC_MIDI_BINDING_BOUND) != (v[13] != 0)) ||
      (!v[25] && (v[26] || v[27])) ||
      (v[25] && v[12] != v[2]) ||
      (!v[16] && (v[17] || v[18] || v[19] || v[20] || v[21] || v[22])) ||
      (v[16] && (v[4] != IPC_MIDI_DIRECTION_IN || !v[18] ||
                v[17] > v[18] || v[19] > v[18])))
    return (orgos_midi_resource_result_t){.call=observation_bad()};
  return r;
}
orgos_midi_resource_result_t orgos_midi_resource_next(uint64_t after) {
  return resource(IPC_MIDI_RESOURCE_NEXT,after);
}
orgos_midi_resource_result_t orgos_midi_resource_get(uint64_t id) {
  return resource(IPC_MIDI_RESOURCE_GET,id);
}
orgos_midi_change_result_t orgos_midi_change_dequeue(uint32_t id,uint32_t serial) {
  orgos_midi_change_result_t r={0};uint64_t v[5]={0};
  static const uint64_t limits[]={32,2,2,UINT32_MAX,UINT32_MAX};
  unsigned char q[8];observation_put32(q,id);observation_put32(q+4,serial);
  r.call=call(IPC_MIDI_CHANGE_DEQUEUE,q,sizeof(q),5,limits,v,&r.result,&r.valid);
  if (r.call.status || !r.valid) return r;
  if (!id || v[0] != id ||
      ((v[1] == IPC_MIDI_BINDING_BOUND) != (v[3] != 0)) ||
      ((v[2] == IPC_MIDI_BINDING_BOUND) != (v[4] != 0)))
    return (orgos_midi_change_result_t){.call=observation_bad()};
  r.port=v[0];r.previous=v[1];r.current=v[2];
  r.previous_generation=v[3];r.current_generation=v[4];return r;
}
