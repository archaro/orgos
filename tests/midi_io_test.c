#include "process_refs.h"
// Production I/O/session path. Context/USB completions modeled, native MIDI real.
#define main midi_resource_fixture_main
#include "midi_resources_test.c"
#undef main
#include "../src/midi_output.c"
#include "user_memory.h"

// Sanitizer global registration retains the ordinary endpoint table too.
// This procedure selects its explicit fixed table, never these endpoints.
#define UNUSED_ENDPOINT(name) \
ipc_result_t name(unsigned int sender,uint64_t op,const unsigned char *q, \
    size_t length,unsigned char *reply,size_t capacity) { \
  (void)sender;(void)op;(void)q;(void)length;(void)reply;(void)capacity; \
  assert(false);return (ipc_result_t){SYSCALL_ENOSYS,0}; \
}
UNUSED_ENDPOINT(ipc_echo)
UNUSED_ENDPOINT(ipc_console)
UNUSED_ENDPOINT(ipc_time)
UNUSED_ENDPOINT(ipc_usb_service)
UNUSED_ENDPOINT(ipc_memory)
UNUSED_ENDPOINT(ipc_system)
UNUSED_ENDPOINT(ipc_midi_observation)
#undef UNUSED_ENDPOINT

// Exercise production staging; only the address-space copy edges are modeled.
static bool reject_reply,fail_copy_out;
bool user_memory_validate(unsigned int id,vaddr_t address,size_t length,
    user_memory_access_t access) {
  return id==sender && address && length && !(access==USER_MEMORY_WRITE && reject_reply);
}
bool user_memory_copy_from(unsigned int id,void *to,vaddr_t from,size_t length) {
  (void)id;memcpy(to,(const void *)(uintptr_t)from,length);return true;
}
bool user_memory_copy_to(unsigned int id,vaddr_t to,const void *from,size_t length) {
  (void)id;if (fail_copy_out) return false;
  memcpy((void *)(uintptr_t)to,from,length);return true;
}
static void staged_read(uint64_t input) {
  unsigned char q[8],reply[128];obs_put64(q,input);
  const ipc_endpoint_t endpoint={7,true,ipc_midi_io};ipc_outcome_t outcome;
  uint64_t args[]={7,18,(uintptr_t)q,8,(uintptr_t)reply,128};
  begin(0);unsigned int depth=inputs[0].info.queue_depth;
  reject_reply=true;assert(ipc_transfer(0,args,&endpoint,1,&outcome));
  assert(outcome.result.status==SYSCALL_EFAULT && !outcome.invocations);
  reject_reply=false;args[5]=127;assert(ipc_transfer(0,args,&endpoint,1,&outcome));
  assert(outcome.result.status==SYSCALL_ENOBUFS && outcome.invocations==1);
  assert(inputs[0].info.queue_depth==depth);
  args[5]=128;fail_copy_out=true;assert(ipc_transfer(0,args,&endpoint,1,&outcome));
  assert(outcome.invariant==IPC_INVARIANT_COPY_OUT && outcome.invocations==1);
  assert(inputs[0].info.queue_depth==depth-1);fail_copy_out=false;end();
  // ipc_call panics on this invariant. No reinsertion or soft retry contract.
}

static uint64_t begin_session(uint64_t resource) {
  orgos_midi_io_result_t r=orgos_midi_sysex_begin(resource);
  if (r.call.status || !r.valid || r.result!=IPC_MIDI_OK)
    fprintf(stderr,"begin resource %llu owner %u: transport %lld result %u\n",
        (unsigned long long)resource,sender,(long long)r.call.status,r.result);
  assert(!r.call.status && r.valid && r.result==IPC_MIDI_OK && r.id!=resource);
  return r.id;
}
static void release_session(uint64_t id) {
  orgos_midi_io_result_t r=orgos_midi_session_release(id);
  assert(!r.call.status && r.valid && r.result==IPC_MIDI_OK);
}
static orgos_midi_session_t session_get(uint64_t id) {
  orgos_midi_session_result_t r=orgos_midi_session_get(id);
  assert(!r.call.status && r.valid && r.result==IPC_MIDI_OK);return r.info;
}
static void drain(void) {
  for (unsigned int n=0;n<16;n++) {ticks+=100000;midi_output_service();}
  for (unsigned int n=0;n<2;n++) {
    midi_output_info_t i;
    if (midi_output_get_info(n ? 1000 : generation,&i)) assert(!i.queue_depth && !i.in_flight);
  }
}
static size_t decode(unsigned int slot,unsigned char *bytes) {
  size_t count=0;
  static const unsigned int sizes[16]={0,0,2,3,3,1,2,3,3,3,3,3,2,2,3,1};
  for (size_t n=0;n<captured[slot];n+=4) {
    unsigned int size=sizes[capture[slot][n]&15];
    for (unsigned int j=0;j<size;j++) bytes[count++]=capture[slot][n+1+j];
  }
  return count;
}
static void invalid_requests(uint64_t input,uint64_t output,uint64_t session) {
  begin(0);unsigned char q[256]={0},reply[256];
  unsigned int old_depth=inputs[0].info.queue_depth;
  uint64_t old_accepted=outputs[0].info.accepted,old_ids=resource_serial;
  for (uint64_t op=18;op<=27;op++) {
    size_t length=op==19 || op==21 || op==27 ? 16 : 8;
    size_t size=op==18 ? 128 : op==19 || op==20 || op==26 ? 32 :
      op==21 ? 48 : op==27 ? 80 : 184;
    memset(q,0,sizeof(q));obs_put64(q,op==18 ? input : op==19 || op==20 ? output : session);
    if (op==27) {obs_put64(q,0);obs_put64(q+8,10);}
    for (size_t n=0;n<=257;n++) if (n!=length) {
      // A reported oversized count is rejected without reading that extent.
      if (op==27) continue; // Requires separate observation grant.
      assert(ipc_midi_io(0,op,q,n,reply,size).status==SYSCALL_EINVAL);
    }
    if (op!=27) assert(ipc_midi_io(0,op,q,length,reply,size-1).status==SYSCALL_ENOBUFS);
  }
  memset(q,0,sizeof(q));obs_put64(q,session);q[12]=1;
  assert(ipc_midi_io(0,21,q,16,reply,48).status==SYSCALL_EINVAL);
  memset(q,0,sizeof(q));obs_put64(q,output);q[8]=1;q[9]=0xf8;q[10]=1;
  assert(ipc_midi_io(0,19,q,16,reply,32).status==SYSCALL_EINVAL);
  assert(ipc_midi_io(0,(1ULL<<32)|18,q,8,reply,128).status==SYSCALL_ENOSYS);
  end();assert(inputs[0].info.queue_depth==old_depth && outputs[0].info.accepted==old_accepted && resource_serial==old_ids);
}
static void wait_probe(uint64_t id,bool expected_ready,bool expected_failed) {
  bool ready=false,failed=false;
  unsigned int depth=inputs[0].info.queue_depth, aborts=inputs[0].info.pending_aborts;
  midi_resources_wait_ready(test_reference(sender),id,&ready,&failed);
  assert(ready==expected_ready && failed==expected_failed && claim<0 &&
      inputs[0].info.queue_depth==depth && inputs[0].info.pending_aborts==aborts);
}
int main(void) {
  for (unsigned int n=0;n<PROCESS_CAPACITY;n++) contexts[n]=(el0_context_info_t){.instance=10+n,
    .state=EL0_CONTEXT_READY,.workload=EL0_WORKLOAD_APPLICATION,.lifetime=EL0_INSTANCE_LIVE};
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,test_reference(0)));
  assert(orgos_midi_bind(1,0,1,0,0).valid && orgos_midi_bind(2,0,1,0,1).valid &&
      orgos_midi_bind(3,0,1,1,1).valid && orgos_midi_bind(4,0,1,1,0).valid);
  second_device=true;assert(orgos_midi_bind(5,0,1000,0,1).valid);
  uint64_t in=open_port(1),out=open_port(2),other=open_port(3),cable1=open_port(4);
  sender=1;uint64_t independent=open_port(5);sender=0;
  begin(0);
  assert(midi_resources_wait_enrol(test_reference(0),in)==SYSCALL_OK &&
      midi_resources_wait_enrol(test_reference(0),out)==SYSCALL_EINVAL &&
      midi_resources_wait_enrol(test_reference(0),independent)==SYSCALL_EACCES &&
      midi_resources_wait_enrol(test_reference(0),UINT64_MAX)==SYSCALL_EINVAL);
  end();
  assert(midi_resources_wait_enrol(test_reference(0),in)==SYSCALL_EACCES);
  wait_probe(in,false,false);
  packet(0,42);
  wait_probe(in,true,false); wait_probe(in,true,false); wait_probe(cable1,false,false);
  uint64_t s=begin_session(out);assert(orgos_midi_session_get(out).result==IPC_MIDI_STALE);
  assert(orgos_midi_resource_get(s).result==IPC_MIDI_STALE);
  invalid_requests(in,out,s);
  sender=1;
  assert(orgos_midi_read(in).call.status==SYSCALL_EACCES);
  assert(orgos_midi_write(out,0xb0,3,1,2).call.status==SYSCALL_EACCES);
  assert(orgos_midi_sysex_payload(s,NULL,0).call.status==SYSCALL_EACCES);
  assert(orgos_midi_sysex_end(s).call.status==SYSCALL_EACCES);
  assert(orgos_midi_sysex_cancel(s).call.status==SYSCALL_EACCES);
  assert(orgos_midi_session_get(s).call.status==SYSCALL_EACCES);
  uint64_t independent_session=begin_session(independent);
  assert(orgos_midi_sysex_end(independent_session).result==IPC_MIDI_OK);
  release_session(independent_session);sender=0;
  assert(orgos_midi_sysex_begin(other).result==IPC_MIDI_BUSY);
  assert(orgos_midi_write(other,0xf8,1,0,0).result==IPC_MIDI_BUSY);
  assert(orgos_midi_close(out).result==IPC_MIDI_BUSY);
  unsigned char invalid[]={1,2,3,0x80};
  assert(orgos_midi_sysex_payload(s,invalid,4).result==IPC_MIDI_INVALID_ARGUMENT);
  assert(!session_get(s).accepted_total);
  assert(orgos_midi_sysex_payload(s,NULL,0).result==IPC_MIDI_OK);
  assert(orgos_midi_sysex_end(s).result==IPC_MIDI_OK);
  assert(orgos_midi_sysex_end(s).result==IPC_MIDI_NOT_OPEN);
  uint64_t replacement=begin_session(out);
  assert(orgos_midi_sysex_end(s).result==IPC_MIDI_NOT_OPEN);
  assert(session_get(replacement).claim_present);
  assert(orgos_midi_sysex_cancel(replacement).result==IPC_MIDI_OK);
  assert(orgos_midi_sysex_cancel(replacement).result==IPC_MIDI_OK);
  release_session(s);release_session(replacement);drain();captured[1]=0;
  // Short messages preserve native vocabulary and all-or-none queue acceptance.
  assert(orgos_midi_write(out,0x90,3,60,100).result==IPC_MIDI_OK);
  assert(orgos_midi_write(out,0xc0,2,5,0).result==IPC_MIDI_OK);
  assert(orgos_midi_write(out,0xf8,1,0,0).result==IPC_MIDI_OK);
  uint64_t accepted_before=outputs[0].info.accepted;
  assert(orgos_midi_write(out,0x90,2,1,0).result==IPC_MIDI_INVALID_ARGUMENT);
  assert(orgos_midi_write(out,0x90,3,128,2).result==IPC_MIDI_INVALID_ARGUMENT);
  assert(outputs[0].info.accepted==accepted_before);
  drain();unsigned char decoded[8192];size_t count=decode(1,decoded);
  assert(count==6 && decoded[0]==0x90 && decoded[1]==60 && decoded[2]==100 &&
      decoded[3]==0xc0 && decoded[4]==5 && decoded[5]==0xf8);captured[1]=0;
  for (unsigned int n=0;n<64;n++) assert(orgos_midi_write(out,0xf8,1,0,0).accepted);
  accepted_before=outputs[0].info.accepted;
  orgos_midi_io_result_t full=orgos_midi_write(out,0xf8,1,0,0);
  assert(full.result==IPC_MIDI_QUEUE_FULL && full.valid && !full.accepted &&
      outputs[0].info.accepted==accepted_before);drain();captured[1]=0;
  const uint8_t statuses[]={0xf1,0xf2,0xf3,0xf6,0xf7,0xfa,0xfb,0xfc,0xfe,0xff};
  for (unsigned int n=0;n<sizeof(statuses);n++) {
    unsigned int length=statuses[n]==0xf2 ? 3 : statuses[n]==0xf1 || statuses[n]==0xf3 ? 2 : 1;
    assert(orgos_midi_write(out,statuses[n],length,0,0).accepted);
  }
  accepted_before=outputs[0].info.accepted;
  const uint8_t unsupported[]={0,0x7f,0xf0,0xf4,0xf5,0xf9,0xfd};
  for (unsigned int n=0;n<sizeof(unsupported);n++)
    assert(orgos_midi_write(out,unsupported[n],1,0,0).result==IPC_MIDI_INVALID_ARGUMENT);
  assert(outputs[0].info.accepted==accepted_before);drain();captured[1]=0;
  // Maximal payload, exact partial prefix, suffix retry and repeated end.
  s=begin_session(out);unsigned char payload[240];
  for (unsigned int n=0;n<240;n++) payload[n]=n%128;
  orgos_midi_payload_result_t part=orgos_midi_sysex_payload(s,payload,240);
  assert(part.result==IPC_MIDI_QUEUE_FULL && part.accepted==193);
  assert(orgos_midi_sysex_end(s).result==IPC_MIDI_QUEUE_FULL);
  assert(session_get(s).state==IPC_MIDI_SESSION_END_PENDING);
  // An end intent blocks new payload; cancel or finish before another stream.
  assert(orgos_midi_sysex_payload(s,payload+part.accepted,240-part.accepted).result==IPC_MIDI_BUSY);
  drain();assert(orgos_midi_sysex_end(s).result==IPC_MIDI_OK);drain();
  count=decode(1,decoded);assert(count==part.accepted+2 && decoded[0]==0xf0 &&
      !memcmp(decoded+1,payload,part.accepted) && decoded[count-1]==0xf7);
  release_session(s);captured[1]=0;
  s=begin_session(out);part=orgos_midi_sysex_payload(s,payload,240);
  assert(part.result==IPC_MIDI_QUEUE_FULL && part.accepted==193);
  drain();orgos_midi_payload_result_t tail=orgos_midi_sysex_payload(s,payload+193,47);
  assert(tail.result==IPC_MIDI_OK && tail.accepted==47);
  assert(orgos_midi_sysex_end(s).result==IPC_MIDI_OK);drain();
  count=decode(1,decoded);assert(count==242 && decoded[0]==0xf0 && decoded[241]==0xf7 && !memcmp(decoded+1,payload,240));
  release_session(s);captured[1]=0;
  // Full queue retains cancellation/claim; successful retry enqueues one EOX.
  s=begin_session(out);part=orgos_midi_sysex_payload(s,payload,191);
  assert(part.result==IPC_MIDI_OK && part.accepted==191 && outputs[0].info.queue_depth==64);
  assert(orgos_midi_sysex_cancel(s).result==IPC_MIDI_QUEUE_FULL);
  assert(session_get(s).claim_present && session_get(s).state==IPC_MIDI_SESSION_CANCEL_PENDING);
  drain();assert(orgos_midi_sysex_cancel(s).result==IPC_MIDI_OK);
  assert(orgos_midi_sysex_cancel(s).result==IPC_MIDI_OK);drain();
  count=decode(1,decoded);assert(count==193 && decoded[192]==0xf7);release_session(s);
  // Input consumes exactly one event; missing replies never reinsert it.
  orgos_midi_event_result_t event=orgos_midi_read(in);
  assert(event.result==IPC_MIDI_OK && event.info.type==IPC_MIDI_EVENT_SHORT && event.info.data1==42);
  assert(orgos_midi_read(in).result==IPC_MIDI_EMPTY);
  packet(1,11); wait_probe(in,false,false); wait_probe(cable1,true,false);
  assert(orgos_midi_read(cable1).info.data1==11);
  packet(0,44);staged_read(in);
  assert(orgos_midi_read(in).result==IPC_MIDI_EMPTY);
  packet(0,43);lost_reply=true;assert(orgos_midi_read(in).call.status==SYSCALL_EFAULT);lost_reply=false;
  assert(orgos_midi_read(in).result==IPC_MIDI_EMPTY);
  // Overflow: accepted SysEx prefix, terminal ABORT, sticky DATA_LOST; other cable survives.
  usb_midi_event_t raw={.cable=0,.cin=4,.length=3,.data={0xf0,1,2}};
  assert(input_accept(generation,&raw,&inputs[0]));
  raw.data[0]=1;raw.data[1]=2;raw.data[2]=3;
  for (unsigned int n=0;n<25;n++) assert(input_accept(generation,&raw,&inputs[0]));
  packet(1,99);bool abort_seen=false;unsigned int events=0;
  for (;;) {
    bool available=inputs[0].info.cable[0].queue_depth || inputs[0].info.cable[0].pending_abort;
    wait_probe(in,available,!available);
    event=orgos_midi_read(in);
    if (event.result==IPC_MIDI_DATA_LOST) break;
    assert(event.result==IPC_MIDI_OK && !abort_seen);events++;
    if (event.info.type==IPC_MIDI_EVENT_SYSEX_ABORT) abort_seen=true;
  }
  assert(events>0 && abort_seen && orgos_midi_read(cable1).info.data1==99);
  close_resource(in);in=open_port(1);assert(orgos_midi_read(in).result==IPC_MIDI_EMPTY);
  packet(0,55);connected=false;midi_ports_usb_service();
  wait_probe(in,true,false);
  assert(orgos_midi_read(in).info.retired && orgos_midi_read(in).result==IPC_MIDI_DISCONNECTED);
  wait_probe(in,false,true);
  connected=true;generation++;rx_running=false;subscription=false;midi_ports_usb_service();
  uint64_t new_in=open_port(1);assert(orgos_midi_read(new_in).result==IPC_MIDI_EMPTY);
  wait_probe(new_in,false,false); wait_probe(in,false,true);
  close_resource(in);assert(orgos_midi_read(new_in).result==IPC_MIDI_EMPTY);
  wait_probe(in,false,true);
  // Console parses all arguments before mutation and requires exact identities.
  close_resource(out);out=open_port(2);
  uint64_t before_ui=outputs[0].info.accepted;char line[160];
  snprintf(line,sizeof(line),"port write resource %llu 90 01 02 garbage",(unsigned long long)out);
  command(line,COMMAND_CONTINUE);assert(outputs[0].info.accepted==before_ui);
  const char *invalid_bytes[]={"9", "900", "0x90", "gg", "90 0g", "90 01 02 03"};
  for (unsigned int n=0;n<sizeof(invalid_bytes)/sizeof(invalid_bytes[0]);n++) {
    snprintf(line,sizeof(line),"port write resource %llu %s",
        (unsigned long long)out,invalid_bytes[n]);
    command(line,COMMAND_CONTINUE);assert(outputs[0].info.accepted==before_ui);
  }
  s=begin_session(out);assert(orgos_midi_sysex_cancel(s).result==IPC_MIDI_OK);
  replacement=begin_session(out);
  command("port sysex cancel 2",COMMAND_CONTINUE);
  assert(strstr(output_text,"ambiguous") && session_get(replacement).claim_present);
  snprintf(line,sizeof(line),"port sysex write session %llu 01 02 80",(unsigned long long)replacement);
  command(line,COMMAND_CONTINUE);assert(!session_get(replacement).accepted_total);
  snprintf(line,sizeof(line),"port sysex cancel session %llu",(unsigned long long)replacement);
  command(line,COMMAND_CONTINUE);assert(!session_get(replacement).claim_present);
  release_session(s);release_session(replacement);
  packet(0,77);output_failure=true;
  snprintf(line,sizeof(line),"port read resource %llu",(unsigned long long)new_in);
  command(line,COMMAND_OUTPUT_ERROR);output_failure=false;
  assert(orgos_midi_read(new_in).result==IPC_MIDI_EMPTY);
  snprintf(line,sizeof(line),"port write resource %llu 90 01 02",(unsigned long long)out);
  output_failure=true;command(line,COMMAND_OUTPUT_ERROR);output_failure=false;
  assert(outputs[0].info.accepted==before_ui+1);drain();
  // Session history cannot block context reuse once all obligations resolve.
  close_resource(new_in);close_resource(cable1);close_resource(other);close_resource(out);
  sender=1;close_resource(independent);sender=0;
  // Capacity is real retained history; native claim acquisition stays bounded.
  out=open_port(2);sender=1;independent=open_port(5);sender=0;
  uint64_t ids[2][32];
  for (unsigned int owner=0;owner<2;owner++) {
    sender=owner;
    for (unsigned int n=0;n<32;n++) {
      ids[owner][n]=begin_session(owner ? independent : out);
      assert(orgos_midi_sysex_cancel(ids[owner][n]).result==IPC_MIDI_OK);
    }
    assert(orgos_midi_sysex_begin(owner ? independent : out).result==IPC_MIDI_INSTANCE_FULL);
  }
  unsigned int high=PROCESS_CAPACITY-1U;
  sender=high;uint64_t high_out=open_port(3);
  assert(orgos_midi_sysex_begin(high_out).result==IPC_MIDI_TABLE_FULL);
  close_resource(high_out);sender=0;
  for (unsigned int owner=0;owner<2;owner++) {
    sender=owner;for (unsigned int n=0;n<32;n++) release_session(ids[owner][n]);
  }
  sender=0;
  // A high-slot process owns a real native SysEx claim. Another process
  // cannot use it, and copied cleanup attribution survives owner termination.
  sender=high;high_out=open_port(3);uint64_t high_session=begin_session(high_out);
  sender=0;
  assert(orgos_midi_session_get(high_session).call.status==SYSCALL_EACCES);
  sender=high;assert(orgos_midi_sysex_payload(high_session,payload,2).result==IPC_MIDI_OK);
  uint64_t high_instance=contexts[high].instance;
  contexts[high].lifetime=EL0_INSTANCE_TERMINATED;
  midi_resources_revoke(high,high_instance);
  assert(midi_resources_status(high,high_instance)==INSTANCE_RECLAIM_PENDING);
  sender=0;assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  orgos_midi_cleanup_result_t high_cleanup=orgos_midi_cleanup(high,high_instance);
  assert(!high_cleanup.call.bad_reply && high_cleanup.valid &&
      high_cleanup.info.context==high && high_cleanup.info.instance==high_instance);
  for (unsigned int n=0;n<128;n++) {drain();midi_resources_step();}
  assert(midi_resources_status(high,high_instance)==INSTANCE_RECLAIM_COMPLETE);
  contexts[high].instance+=100;contexts[high].lifetime=EL0_INSTANCE_LIVE;
  contexts[high].state=EL0_CONTEXT_READY;
  assert(orgos_midi_cleanup(high,high_instance).result==IPC_MIDI_STALE);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,contexts[0].instance);drain();
  // Actual claims and normal output service unblock production death cleanup.
  s=begin_session(out);assert(orgos_midi_sysex_payload(s,payload,191).result==IPC_MIDI_OK);
  contexts[0].lifetime=EL0_INSTANCE_TERMINATED;midi_resources_revoke(0,10);
  assert(midi_resources_status(0,10)==INSTANCE_RECLAIM_PENDING);
  midi_resources_step();assert(sessions[0].id && outputs[0].info.sysex_active);
  assert(midi_resources_status(0,10)==INSTANCE_RECLAIM_PENDING);
  drain();midi_resources_step();
  assert(!outputs[0].info.sysex_active && midi_resources_status(0,10)==INSTANCE_RECLAIM_COMPLETE);
  assert(outputs[0].info.queue_depth==1);drain(); // App gone; subsystem still owns EOX.
  // Native encoder failure retains the claim; independent IN cleanup proceeds.
  contexts[0].instance=12;contexts[0].lifetime=EL0_INSTANCE_LIVE;
  out=open_port(2);in=open_port(1);s=begin_session(out);
  assert(orgos_midi_sysex_payload(s,payload,2).accepted==2);
  drain();outputs[0].config.out_found=false;
  assert(orgos_midi_sysex_cancel(s).result==IPC_MIDI_FAILED);
  assert(session_get(s).state==IPC_MIDI_SESSION_BLOCKED && session_get(s).claim_present);
  contexts[0].lifetime=EL0_INSTANCE_TERMINATED;midi_resources_revoke(0,12);
  for (unsigned int n=0;n<128;n++) midi_resources_step();
  midi_cleanup_info_t ci;assert(midi_resources_cleanup_info(0,12,&ci));
  assert(ci.resources==1 && ci.sessions==1 && ci.blocked && ci.phase==1 && ci.result==IPC_MIDI_FAILED);
  assert(midi_resources_status(0,12)==INSTANCE_RECLAIM_BLOCKED);
  outputs[0].config.out_found=true;
  for (unsigned int n=0;n<128;n++) midi_resources_step();
  assert(midi_resources_status(0,12)==INSTANCE_RECLAIM_COMPLETE);drain();
  // Cross-domain/exhaustion and lost begin reply reconciliation.
  contexts[0].instance=14;contexts[0].lifetime=EL0_INSTANCE_LIVE;
  out=open_port(2);lost_reply=true;assert(orgos_midi_sysex_begin(out).call.status==SYSCALL_EFAULT);lost_reply=false;
  orgos_midi_session_result_t found=orgos_midi_session_next(0);assert(found.valid);s=found.info.id;
  assert(orgos_midi_sysex_cancel(s).result==IPC_MIDI_OK);release_session(s);
  // Public codec rejects corrupted identities, canonical booleans and counts.
  s=begin_session(out);
  corrupt_offset=8;corrupt_value=s+100;
  assert(orgos_midi_session_get(s).call.bad_reply);
  corrupt_offset=8+8*8;corrupt_value=2;
  assert(orgos_midi_session_get(s).call.bad_reply);corrupt_offset=SIZE_MAX;
  corrupt_offset=16;corrupt_value=241;
  assert(orgos_midi_sysex_payload(s,payload,2).call.bad_reply);
  corrupt_offset=SIZE_MAX;
  assert(session_get(s).accepted_total==2); // Bad presentation is no rollback.
  lost_reply=true;
  assert(orgos_midi_sysex_payload(s,payload+2,2).call.status==SYSCALL_EFAULT);
  lost_reply=false;
  assert(session_get(s).accepted_total==4 && session_get(s).last_accepted==2);
  assert(orgos_midi_sysex_cancel(s).result==IPC_MIDI_OK);release_session(s);
  // Packet boundaries including empty, staged tails and the largest full call.
  const size_t lengths[]={0,1,2,3,4,5,6,7,239,240};
  for (unsigned int n=0;n<sizeof(lengths)/sizeof(lengths[0]);n++) {
    drain();captured[1]=0;s=begin_session(out);size_t sent=0;
    do {
      orgos_midi_payload_result_t r=orgos_midi_sysex_payload(s,payload+sent,lengths[n]-sent);
      assert(r.valid && (r.result==IPC_MIDI_OK || r.result==IPC_MIDI_QUEUE_FULL));
      sent+=r.accepted;drain();
    } while (sent<lengths[n]);
    assert(orgos_midi_sysex_end(s).result==IPC_MIDI_OK);drain();
    count=decode(1,decoded);assert(count==lengths[n]+2 && decoded[0]==0xf0 &&
        decoded[count-1]==0xf7 && !memcmp(decoded+1,payload,lengths[n]));release_session(s);
  }
  s=begin_session(out);outputs[0].info.sysex_fragments=UINT32_MAX;
  assert(orgos_midi_sysex_payload(s,payload,2).accepted==2);
  assert(outputs[0].info.sysex_fragments==UINT32_MAX);
  assert(orgos_midi_sysex_cancel(s).result==IPC_MIDI_OK);release_session(s);drain();
  uint32_t saved_claim=next_sysex_claim;next_sysex_claim=0;
  assert(orgos_midi_sysex_begin(out).result==IPC_MIDI_FAILED);
  assert(!outputs[0].info.sysex_active);next_sysex_claim=saved_claim;
  uint64_t saved=resource_serial;resource_serial=UINT64_MAX;
  assert(orgos_midi_sysex_begin(out).result==IPC_MIDI_ID_EXHAUSTED);resource_serial=saved;
  // A failed transport retains subsystem-owned output, independently of claim release.
  s=begin_session(out);assert(orgos_midi_sysex_payload(s,payload,2).accepted==2);
  transport_hold=true;ticks+=100000;midi_output_service();
  assert(outputs[0].info.in_flight && hardware[1].state==XHCI_BULK_OUT_ASYNC_PENDING);
  outputs[0].info.state=MIDI_OUTPUT_FAILED;
  unsigned int queued=outputs[0].info.queue_depth;
  orgos_midi_session_result_t cancelled=orgos_midi_sysex_cancel(s);
  assert(cancelled.result==IPC_MIDI_OK && cancelled.info.termination==IPC_MIDI_TERMINATION_CANCEL_OFFLINE);
  assert(outputs[0].info.in_flight && outputs[0].info.queue_depth==queued &&
      hardware[1].state==XHCI_BULK_OUT_ASYNC_PENDING);
  assert(orgos_midi_sysex_cancel(s).result==IPC_MIDI_OK);release_session(s);
  close_resource(out);sender=1;close_resource(independent);
  puts("MIDI I/O: PASS (real native claims/queues, partial payload, cancellation, input loss/retirement, 64/32 sessions, owner protection)");
  puts("Modeled USB completions are not physical MIDI delivery or target EL0 execution.");
  return 0;
}
