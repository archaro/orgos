#include "process_refs.h"
// Fixed application/native MIDI procedure. USB, clock, CPU and UART edges modeled.
#define main resource_fixture_main
#define orgos_ipc_call resource_test_ipc_call
#include "midi_resources_test.c"
#undef orgos_ipc_call
#undef main
#include "../src/midi_output.c"
#include "../userspace/applications/console/midi_work.c"
#define main console_application_main
#define input ui_input
#define output ui_output
#define present ui_present
#define flush ui_flush
#include "../userspace/applications/console/main.c"
#undef flush
#undef present
#undef output
#undef input
#undef main
#include "console_abi.h"
#include "time_abi.h"

static uint64_t clock_us=1000;
static uint64_t lose_operation=UINT64_MAX;
static unsigned int time_budget=UINT32_MAX, writes, reads, uart_calls, zero_uart;
static size_t uart_bytes;
static orgos_wait_t waited;
static orgos_wait_result_t wait_reply={0,SYSCALL_WAIT_TERMINAL};
orgos_wait_result_t orgos_wait(const orgos_wait_t *w) {
  waited=*w;
  return wait_reply;
}
uint64_t timer_uptime_us(void) {return clock_us;}
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint,uint64_t op,
    const void *q,size_t n,void *reply,size_t capacity) {
  if (endpoint==IPC_ENDPOINT_TIME) {
    if (time_budget!=UINT32_MAX) {
      if (!time_budget) return (orgos_ipc_result_t){SYSCALL_EFAULT,0};
      time_budget--;
    }
    begin(sender);ipc_result_t r=ipc_time(sender,op,q,n,reply,capacity);end();
    return (orgos_ipc_result_t){r.status,r.length};
  }
  if (endpoint==IPC_ENDPOINT_CONSOLE) {
    assert(op==IPC_CONSOLE_WRITE && n<=128 && capacity==4);
    uart_calls++;clock_us+=1000;
    size_t accepted=zero_uart ? (zero_uart--,0) : n;
    uart_bytes+=accepted;
    for (unsigned int b=0;b<4;b++) ((unsigned char *)reply)[b]=accepted>>(8*b);
    return (orgos_ipc_result_t){0,4};
  }
  if (op==IPC_MIDI_WRITE) writes++;
  if (op==IPC_MIDI_READ) reads++;
  bool saved=lost_reply;if (op==lose_operation) lost_reply=true;
  orgos_ipc_result_t r=resource_test_ipc_call(endpoint,op,q,n,reply,capacity);
  lost_reply=saved;return r;
}
static void pattern(uint8_t value) {
  usb_midi_event_t raw={.cable=0,.cin=0xb,.length=3,.data={0xbf,0x66,value}};
  assert(input_accept(generation,&raw,&inputs[0]));
}
static void drain_output(void) {
  for (unsigned int n=0;n<16;n++) {ticks+=100000;midi_output_service();}
  assert(!outputs[0].info.queue_depth && !outputs[0].info.in_flight);
}
static void policy(const char *args) {command(args,COMMAND_CONTINUE);}
static void steps(unsigned int n) {while (n--) console_midi_work();}
static void verify_begin(unsigned int count,bool automatic) {
  char text[100];snprintf(text,sizeof(text),"port verify start 1 %u%s",count,automatic ? " auto" : "");
  policy(text);assert(verifier.running && verifier.expected==count && verifier.automatic==automatic);
}
static void generate_begin(unsigned int count,unsigned int rate) {
  char text[100];snprintf(text,sizeof(text),"port generate start 2 %u %u",count,rate);
  policy(text);assert(generator.state==RUNNING && generator.requested==count && generator.rate==rate);
}
static void freeze_checks(void) {
  verifier_t saved=verifier;unsigned int before=reads;
  policy("port verify status");steps(2);
  assert(!memcmp(&saved,&verifier,sizeof(saved)) && reads==before);
}
int main(void) {
  for (unsigned int n=0;n<2;n++) contexts[n]=(el0_context_info_t){.instance=10+n,
    .state=EL0_CONTEXT_READY,.workload=EL0_WORKLOAD_APPLICATION,.lifetime=EL0_INSTANCE_LIVE};
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,test_reference(0)));
  assert(orgos_midi_bind(1,0,1,0,0).valid && orgos_midi_bind(2,0,1,0,1).valid &&
      orgos_midi_bind(3,0,1,1,0).valid);
  uint64_t in=open_port(1),out=open_port(2),other=open_port(3);
  // Restricted observation never grants ownership or consumes input.
  assert(orgos_midi_resource_readiness(in).call.status==SYSCALL_EACCES);
  policy("port verify start 1 10 auto");assert(!verifier.pin.id);
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  assert(orgos_midi_resource_readiness(in).info.ready);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,10);
  sender=1;assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(1)));
  assert(orgos_midi_resource_readiness(in).call.status==SYSCALL_EACCES);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,1,11);sender=0;assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  // Full protocol shape and initialized reply checks through the real handler.
  begin(0);unsigned char q[256]={0},reply[80];obs_put64(q,in);
  for (size_t n=0;n<=257;n++) if (n!=8)
    assert(ipc_midi_io(0,28,q,n,reply,80).status==SYSCALL_EINVAL);
  assert(ipc_midi_io(0,28,q,8,reply,79).status==SYSCALL_ENOBUFS);
  assert(ipc_midi_io(0,(1ULL<<32)|28,q,8,reply,80).status==SYSCALL_ENOSYS);end();
  corrupt_offset=64;corrupt_value=2;
  assert(orgos_midi_resource_readiness(in).call.bad_reply);corrupt_offset=SIZE_MAX;
  // Device-wide FIFO/staging, other cable backlog and pending ABORTs gate start.
  rx_model_depth=1;assert(!orgos_midi_resource_readiness(in).info.ready);rx_model_depth=0;
  rx_model_staged=1;assert(!orgos_midi_resource_readiness(in).info.ready);rx_model_staged=0;
  packet(1,1);assert(!orgos_midi_resource_readiness(in).info.ready);
  assert(orgos_midi_read(other).result==IPC_MIDI_OK);
  inputs[0].info.pending_aborts=1;inputs[0].info.cable[1].pending_abort=true;
  assert(!orgos_midi_resource_readiness(in).info.ready);inputs[0].info.cable[1].pending_abort=false;inputs[0].info.pending_aborts=0;
  // Manual pattern crosses cyclic boundaries, default 64 and exact drain limits.
  verify_begin(256,false);
  unsigned int quiet_reads=reads;
  assert(!console_midi_wait() && waited.events==SYSCALL_WAIT_TERMINAL &&
      !waited.midi_resource && !waited.deadline_us && reads==quiet_reads);
  for (unsigned int batch=0;batch<4;batch++) {
    for (unsigned int n=0;n<64;n++) pattern((batch*64+n)&127);
    policy("port verify drain");assert(verifier.observed==(batch+1)*64);
  }
  policy("port verify status");assert(strstr(output_text,"PASS"));
  policy("port verify stop");freeze_checks();
  verify_begin(2,false);pattern(0);pattern(1);policy("port verify drain 1");
  assert(verifier.observed==1);policy("port verify drain 0");policy("port verify drain 65");
  assert(verifier.observed==1);policy("port verify drain 1 extra");assert(verifier.observed==1);
  policy("port verify stop");assert(verifier.observed==1);policy("port verify status");
  assert(strstr(output_text,"INCOMPLETE"));assert(orgos_midi_read(in).result==IPC_MIDI_OK);
  // Running automatic mode never reports early PASS and checks extras.
  verify_begin(64,true);
  for (unsigned int n=0;n<64;n++) pattern(n);
  unsigned int before=reads;steps(1);assert(reads-before==32 && verifier.observed==32);
  before=reads;
  assert(!console_midi_wait() && waited.midi_resource==in &&
      waited.events==(SYSCALL_WAIT_TERMINAL|SYSCALL_WAIT_MIDI) && reads==before);
  policy("port verify drain");assert(verifier.observed==32);
  steps(1);policy("port verify status");assert(strstr(output_text,"RUNNING") && !strstr(output_text,"PASS"));
  pattern(64);steps(1);assert(!verifier.mismatches && verifier.observed==65);
  policy("port verify status");assert(strstr(output_text,"FAIL"));policy("port verify stop");freeze_checks();
  verify_begin(2,true);pattern(0);pattern(7);steps(1);policy("port verify stop");
  assert(verifier.mismatches==1 && verifier.first_position==2 && verifier.first.data1==7);
  assert(strstr(output_text,"First mismatch 2 (1-based), expected 1"));
  verify_begin(1,false);
  usb_midi_event_t realtime={.cable=0,.cin=0xf,.length=1,.data={0xf8}};
  assert(input_accept(generation,&realtime,&inputs[0]));policy("port verify drain");
  assert(verifier.mismatches==1 && verifier.first.type==IPC_MIDI_EVENT_SHORT && verifier.first.status==0xf8);
  policy("port verify stop");verify_begin(1,false);
  usb_midi_event_t sysex={.cable=0,.cin=4,.length=3,.data={0xf0,1,2}};
  assert(input_accept(generation,&sysex,&inputs[0]));policy("port verify drain");
  assert(verifier.observed==3 && verifier.mismatches==3 &&
      verifier.first.type==IPC_MIDI_EVENT_SYSEX_BEGIN);
  sysex=(usb_midi_event_t){.cable=0,.cin=5,.length=1,.data={0xf7}};
  assert(input_accept(generation,&sysex,&inputs[0]));policy("port verify drain");
  assert(verifier.observed==4 && verifier.mismatches==4);
  policy("port verify reset");assert(!verifier.pin.id);
  // Reset/stop never flush; restart retains the original native empty checks.
  verify_begin(2,true);pattern(0);policy("port verify reset");assert(orgos_midi_read(in).result==IPC_MIDI_OK);
  verify_begin(2,false);pattern(0);verifier_t saved=verifier;
  policy("port verify start 1 1 auto");assert(!memcmp(&saved,&verifier,sizeof(saved)));
  policy("port read 1");assert(strstr(output_text,"active application policy"));
  assert(inputs[0].info.cable[0].queue_depth==1);policy("port verify reset");assert(orgos_midi_read(in).result==IPC_MIDI_OK);
  // Generator readiness includes shared output, in-flight work and claims.
  assert(orgos_midi_write(out,0xf8,1,0,0).accepted);
  assert(!orgos_midi_resource_readiness(out).info.ready);drain_output();
  orgos_midi_io_result_t s=orgos_midi_sysex_begin(out);assert(s.valid);
  assert(!orgos_midi_resource_readiness(out).info.ready);
  assert(orgos_midi_sysex_cancel(s.id).result==IPC_MIDI_OK);assert(orgos_midi_session_release(s.id).valid);
  // Rounded period, first interval, no catch-up credits, at most one attempt.
  generate_begin(2,3);assert(generator.period==333334);
  uint64_t due=generator.due;before=writes;clock_us=due-1;steps(1);assert(writes==before);
  clock_us=due;steps(1);assert(generator.accepted==1 && writes==before+1 && generator.due==clock_us+333334);
  clock_us+=100000000;steps(1);assert(generator.state==COMPLETE && generator.accepted==2);
  generator_t frozen=generator;
  clock_us+=5000000;steps(3);policy("port generate status");
  assert(!memcmp(&frozen,&generator,sizeof(frozen)));
  char elapsed[80];snprintf(elapsed,sizeof(elapsed),"Elapsed %llu us;",
      (unsigned long long)(frozen.last-frozen.started));
  assert(strstr(output_text,elapsed));drain_output();
  // Definite queue pressure keeps the same value; accepted count is all-or-none.
  generate_begin(2,1000);
  for (unsigned int n=0;n<64;n++) assert(orgos_midi_write(out,0xf8,1,0,0).accepted);
  clock_us=generator.due;steps(1);assert(!generator.accepted && generator.backpressure==1);
  assert(generator.due>clock_us);
  before=writes;steps(3);assert(writes==before && generator.backpressure==1);
  assert(!console_midi_wait() && waited.events==(SYSCALL_WAIT_TERMINAL|SYSCALL_WAIT_DEADLINE) &&
      waited.deadline_us==generator.due);
  drain_output();clock_us=generator.due;steps(1);assert(generator.accepted==1);
  before=writes;steps(1);assert(writes==before);
  policy("port generate stop");assert(generator.state==CANCELLED);drain_output();
  policy("port generate reset");assert(generator.state==IDLE);
  // Simultaneous real native IN and OUT with exact public resource pins.
  captured[1]=0;verify_begin(300,true);generate_begin(300,1000);
  assert(!console_midi_wait() && waited.events==SYSCALL_WAIT_SELECTION &&
      waited.midi_resource==in && waited.deadline_us==generator.due);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,10); // Ongoing work needs only owner rights.
  for (unsigned int n=0;n<300;n++) {
    pattern(n&127);clock_us=generator.due;steps(1);drain_output();
  }
  assert(generator.state==COMPLETE && verifier.observed==300 && !verifier.mismatches);
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  assert(captured[1]==300*4);
  for (unsigned int n=0;n<300;n++) assert(capture[1][n*4+1]==0xbe &&
      capture[1][n*4+2]==0x67 && capture[1][n*4+3]==(n&127));
  policy("port verify stop");policy("port verify status");assert(strstr(output_text,"PASS"));
  // Real presentation continuations provide cycles, including zero progress.
  verify_begin(64,true);for (unsigned int n=0;n<64;n++) pattern(n);
  generate_begin(100,1000);zero_uart=8;uart_calls=0;uart_bytes=0;
  static char large[4096];memset(large,'x',sizeof(large));
  assert(ui_present(large,sizeof(large)) && ui_flush());
  assert(uart_bytes==4096 && uart_calls==40 && work.cycles==34);
  assert(verifier.observed==64 && generator.accepted==34);
  policy("port write 2 90 01 02");assert(strstr(output_text,"active application policy"));
  policy("port sysex begin 2");assert(strstr(output_text,"Stop generation"));
  policy("port verify stop");policy("port generate stop");drain_output();
  // Epoch boundaries retain all local acceptance but do not flush output.
  generate_begin(10,1000);clock_us=generator.due;steps(1);
  unsigned int queued=outputs[0].info.queue_depth;
  assert(queued==1);policy("port generate stop");assert(outputs[0].info.queue_depth==queued);
  policy("port generate reset");assert(outputs[0].info.queue_depth==queued);drain_output();
  // Invalid pacing arguments and arithmetic exhaustion preserve the old run.
  frozen=generator;
  policy("port generate start 2 0 1");policy("port generate start 2 1 0");
  policy("port generate start 2 1 1001");policy("port generate start 2 4294967296 1");
  policy("port generate start 2 1 1 extra");assert(!memcmp(&frozen,&generator,sizeof(frozen)));
  uint64_t normal_clock=clock_us;clock_us=UINT64_MAX;
  policy("port generate start 2 1 1");assert(!memcmp(&frozen,&generator,sizeof(frozen)));
  clock_us=normal_clock;
  // Indeterminate accepted write freezes without replay or a false count.
  generate_begin(2,1000);clock_us=generator.due;lose_operation=IPC_MIDI_WRITE;
  uint64_t accepted=outputs[0].info.accepted;steps(1);lose_operation=UINT64_MAX;
  assert(generator.state==FAILED && generator.failure==TRANSPORT && !generator.accepted &&
      outputs[0].info.accepted==accepted+1);before=writes;steps(4);assert(writes==before);drain_output();
  // Time failure before/after acceptance remains distinct, including exact counts.
  generate_begin(2,1000);clock_us=generator.due;time_budget=1;steps(1);time_budget=UINT32_MAX;
  assert(generator.state==FAILED && generator.failure==TIME_FAILED && !generator.timing_valid && !generator.accepted);
  generate_begin(2,1000);clock_us=generator.due;time_budget=2;steps(1);time_budget=UINT32_MAX;
  assert(generator.state==FAILED && generator.failure==TIME_FAILED && generator.accepted==1);drain_output();
  // Slow rate still observes an invalidated resource before its deadline.
  generate_begin(2,1);assert(orgos_midi_close(out).valid);steps(1);
  assert(generator.state==FAILED && generator.failure==STALE);out=open_port(2);
  generate_begin(2,1);
  verify_begin(1,true);packet(0,55);connected=false;midi_ports_usb_service();steps(1);
  assert(!verifier.running && verifier.failure==DISCONNECTED && verifier.observed==1);
  freeze_checks();
  assert(generator.state==FAILED && generator.failure==DISCONNECTED);
  connected=true;generation++;rx_running=false;subscription=false;midi_ports_usb_service();
  uint64_t replacement=open_port(1);
  saved=verifier;policy("port verify start 1 1 auto");
  assert(strstr(output_text,"ambiguous") && !memcmp(&saved,&verifier,sizeof(saved)));
  assert(!orgos_midi_resource_get(replacement).info.retired_depth);
  assert(orgos_midi_resource_readiness(replacement).info.ready); // Accepted old input was drained before disconnect.
  close_resource(in);assert(orgos_midi_resource_readiness(replacement).info.ready);
  char exact[128];snprintf(exact,sizeof(exact),"port verify start resource %llu 1 auto",
      (unsigned long long)replacement);
  policy(exact);assert(verifier.running && verifier.pin.id==replacement);
  policy("port verify stop");
  // Multiple retained resources require explicit selection even across generations.
  close_resource(out);out=open_port(2);in=replacement;
  verify_begin(1,true);generate_begin(2,1);
  assert(orgos_midi_close(in).valid);
  wait_reply=(orgos_wait_result_t){SYSCALL_EINVAL,0};
  assert(!console_midi_wait() && !verifier.running && generator.state==RUNNING);
  wait_reply=(orgos_wait_result_t){0,SYSCALL_WAIT_TERMINAL};
  policy("port generate stop");
  assert(verifier.failure==STALE && !verifier.running);in=open_port(1);
  verify_begin(1,true);
  inputs[0].info.cable[0].data_lost=true;steps(1);
  assert(!verifier.running && verifier.fault.result==IPC_MIDI_DATA_LOST);freeze_checks();
  policy("port verify reset");close_resource(in);in=open_port(1);
  verify_begin(1,true);verifier.observed=UINT64_MAX-1;pattern(126);
  before=reads;steps(1);assert(verifier.observed==UINT64_MAX &&
      verifier.failure==COUNTER_FULL && reads==before+1);
  policy("port verify reset");
  // Full parse before mutation; no malformed start/stop/reset suffix is accepted.
  verify_begin(10,false);saved=verifier;
  policy("port verify reset extra");policy("port verify start 1 0");
  policy("port verify start 1 1 auto extra");assert(!memcmp(&saved,&verifier,sizeof(saved)));
  policy("port verify reset");generate_begin(2,1);
  connected=false;midi_ports_usb_service();connected=true;generation++;
  rx_running=false;subscription=false;midi_ports_usb_service();steps(1);
  assert(generator.state==FAILED && generator.failure==STALE);
  close_resource(in);close_resource(out);close_resource(other);
  puts("EL0 MIDI policy: native readiness, verifier, pacing, pressure, frozen failures, concurrent cycles and presentation PASS");
  puts("USB/UART/CPU transitions and clock modeled; external delivery and target latency remain unverified.");
  return 0;
}
