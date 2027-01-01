#include "service_process_model.h"
// Fixed procedure: real registry, native handles/retirement/input/output,
// trusted resource table, IPC, clients and console. USB/context edges modeled.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <orgos/ipc.h>
#include <orgos/midi.h>
#include "../src/midi_ports.c"
#include "../src/midi_resources.c"
#include "../src/midi_input.c"
#include "ipc_internal.h"
#include "observation_wire.h"
#include "midi_ports_usb.h"
#include "application_authority.h"
#include "usb_hardware_authority.h"
#include "system_authority.h"
#include "usb.h"
#include "xhci_transfer.h"
#include "../userspace/applications/console/midi_commands.h"

static el0_context_info_t contexts[PROCESS_CAPACITY];
static int claim=-1;
static unsigned int sender;
static uint64_t ticks=100, current_root=0x1000;
static bool connected=true, rx_running, subscription, reject_unsubscribe;
static uint32_t generation=1;
static bool lost_reply;
static size_t corrupt_offset=SIZE_MAX;
static uint64_t corrupt_value;
static unsigned int rx_starts;
static uint32_t rx_model_depth, rx_model_staged;
static bool second_device,transport_hold;
static xhci_bulk_out_async_info_t hardware[3];
static unsigned char capture[3][8192];static size_t captured[3];
static usb_device_t second(void) {
  return (usb_device_t){.generation=1000,.slot_id=2,.root_port=1,
    .parent_slot=1,.parent_port=4,.vendor_id=0x1234,.product_id=0x5678,
    .state=USB_DEVICE_ACTIVE};
}
uint64_t timer_now_us(void) {return ticks++;}
bool el0_context_get_info(unsigned int id,el0_context_info_t *i) {
  if (id>=PROCESS_CAPACITY) return false; *i=contexts[id]; return true;
}
bool el0_context_instance_live(unsigned int id,uint64_t instance) {
  return id<PROCESS_CAPACITY && instance && contexts[id].instance==instance &&
    contexts[id].lifetime==EL0_INSTANCE_LIVE && !contexts[id].kernel_failures;
}
bool el0_context_foreground_quiescent(void) {return claim<0;}
bool el0_context_user_memory_ready(unsigned int id) {return id<PROCESS_CAPACITY;}
bool el0_context_syscall_owned(unsigned int id) {return claim==(int)id;}
static const mmu_address_space_t idle={.root_physical=0x1000};
const mmu_address_space_t *mmu_kernel_address_space(void) {return &idle;}
paddr_t mmu_current_root(void) {return current_root;}
bool mmu_kernel_valid(void) {return current_root==idle.root_physical;}
bool usb_service_available(void) {return true;}
static usb_device_t device(void) {
  return (usb_device_t){.generation=generation,.slot_id=1,.root_port=1,
    .parent_slot=1,.parent_port=3,.vendor_id=0x1234,.product_id=0x5678,
    .state=USB_DEVICE_ACTIVE};
}
bool usb_get_device_at(unsigned int i,usb_device_t *d) {
  *d=i==1 ? second() : device();return i==1 ? second_device : connected && i==0;
}
bool usb_get_device_by_generation(uint32_t g,usb_device_t *d) {
  *d=g==1000 ? second() : device();return g==1000 ? second_device : connected && g==generation;
}
bool usb_get_device_by_slot(uint8_t slot,usb_device_t *d) {
  *d=slot==2 ? second() : device();return slot==2 ? second_device : connected && slot==1;
}
bool usb_get_device_by_connection(uint8_t r,uint8_t h,uint8_t p,usb_device_t *d) {
  *d=p==4 ? second() : device();return p==4 ? second_device && r==1 && h==1 : connected && r==1 && h==1 && p==3;
}
bool usb_get_enumeration_generation(uint32_t g,usb_enum_info_t *i) {
  *i=(usb_enum_info_t){.result=USB_ENUM_OK,.slot_id=1,.hub_port=3,
    .vendor_id=0x1234,.product_id=0x5678,
    .midi={.midi_found=true,.in_found=true,.out_found=true,
      .bulk_in_jacks=16,.bulk_out_jacks=16}};
  if (g==1000) {i->slot_id=2;i->hub_port=4;return second_device;}
  return connected && g==generation;
}
bool xhci_dma_diag_owned(uint8_t slot) {(void)slot;return false;}
bool xhci_bulk_out_async_get(uint8_t slot,xhci_bulk_out_async_info_t *i) {
  assert(slot==1 || slot==2);*i=hardware[slot];return true;
}
xhci_bulk_out_result_t xhci_bulk_out_async_start(uint8_t slot,const uint8_t *data,uint32_t count) {
  assert(slot==1 || slot==2);assert(hardware[slot].state==XHCI_BULK_OUT_ASYNC_IDLE);
  assert(captured[slot]+count<=sizeof(capture[slot]));
  memcpy(capture[slot]+captured[slot],data,count);captured[slot]+=count;
  hardware[slot]=(xhci_bulk_out_async_info_t){.state=transport_hold ?
    XHCI_BULK_OUT_ASYNC_PENDING : XHCI_BULK_OUT_ASYNC_COMPLETE,
    .result=XHCI_BULK_OUT_OK,.transfer={.length=count}};
  return XHCI_BULK_OUT_OK;
}
bool xhci_bulk_out_async_reap(uint8_t slot,xhci_bulk_out_async_info_t *i) {
  if (hardware[slot].state!=XHCI_BULK_OUT_ASYNC_COMPLETE) return false;
  *i=hardware[slot];hardware[slot]=(xhci_bulk_out_async_info_t){0};return true;
}

bool usb_midi_rx_start_auto_generation(uint32_t g) {
  assert(g==generation);rx_running=true;rx_starts++;return true;
}
bool usb_midi_rx_get_info(uint32_t g,usb_midi_rx_info_t *i) {
  *i=(usb_midi_rx_info_t){.generation=g,.slot_id=1,.cables=16,
    .state=rx_running ? USB_MIDI_RX_RUNNING : USB_MIDI_RX_IDLE,
    .queue_depth=rx_model_depth,.staged=rx_model_staged};
  return g==generation;
}
bool usb_midi_rx_subscribe(uint32_t g,usb_midi_rx_consumer_t consumer,void *context) {
  (void)consumer;(void)context;assert(g==generation);
  if (subscription) return false;subscription=true;return true;
}
bool usb_midi_rx_unsubscribe(uint32_t g,usb_midi_rx_consumer_t consumer,void *context) {
  (void)g;(void)consumer;(void)context;
  if (reject_unsubscribe) return false;subscription=false;return true;
}
static void begin(unsigned int id) {assert(claim<0);claim=id;contexts[id].state=EL0_CONTEXT_SYSCALL;}
static void end(void) {contexts[claim].state=EL0_CONTEXT_YIELDED;claim=-1;}
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint,uint64_t operation,
    const void *q,size_t n,void *reply,size_t capacity) {
  assert(endpoint==7 && capacity<=256);begin(sender);
  unsigned char bytes[264];memset(bytes,0xa5,sizeof(bytes));
  ipc_result_t r=operation>=IPC_MIDI_READ && operation<=IPC_MIDI_RESOURCE_READINESS ?
      ipc_midi_io(sender,operation,q,n,bytes+4,capacity) :
      ipc_midi_ports(sender,operation,q,n,bytes+4,capacity);
  assert(r.length<=capacity && (!r.status || !r.length));
  for (size_t k=0;k<sizeof(bytes);k++)
    if (k<4 || k>=4+r.length) assert(bytes[k]==0xa5);
  if (r.length) memcpy(reply,bytes+4,r.length);
  end();
  if (!r.status && corrupt_offset!=SIZE_MAX) {
    assert(corrupt_offset+8<=r.length);obs_put64((unsigned char *)reply+corrupt_offset,corrupt_value);
  }
  if (lost_reply && !r.status) return (orgos_ipc_result_t){SYSCALL_EFAULT,0};
  return (orgos_ipc_result_t){r.status,r.length};
}
static orgos_midi_definition_t get(uint32_t id) {
  orgos_midi_definition_result_t r=orgos_midi_definition_get(id,0);
  assert(!r.call.status && r.valid && r.info.id==id);return r.info;
}
static uint64_t open_port(uint32_t id) {
  orgos_midi_definition_t d=get(id);
  orgos_midi_mutation_result_t r=orgos_midi_open(id,d.serial,d.generation);
  assert(!r.call.status && r.valid && r.id && r.port==id);return r.id;
}
static void close_resource(uint64_t id) {
  orgos_midi_mutation_result_t r=orgos_midi_close(id);
  assert(!r.call.status && r.valid && r.id==id);
}
static orgos_midi_resource_t inspect(uint64_t id,uint32_t status) {
  orgos_midi_resource_result_t r=orgos_midi_resource_get(id);
  assert(!r.call.status && r.valid && r.info.id==id && r.info.native_status==status);
  return r.info;
}
static void packet(unsigned int cable,uint8_t value) {
  usb_midi_event_t p={.cable=cable,.cin=0xb,.length=3,.data={0xb0,0x66,value}};
  assert(input_accept(generation,&p,&inputs[0]));
}
static void malformed(void) {
  unsigned char q[40]={0},r[256];
  midi_resource_t before[64];memcpy(before,resources,sizeof(resources));
  uint64_t serial_before=resource_serial;
  logical_port_t definitions_before[32];memcpy(definitions_before,ports,sizeof(ports));
  uint32_t definition_serial_before=next_definition_serial, token_before=next_open_token;
  begin(0);
  for (uint64_t op=8;op<=17;op++) {
    size_t length=op==10?32:op==11?24:op==13?16:8;
    size_t size=op==14 || op==15?232:op==12 || op==13 || op==16?32:op==17?48:128;
    memset(q,0,sizeof(q));q[0]=1;q[4]=op==8?0:1;
    for (size_t n=0;n<=33;n++) if (n!=length)
      assert(ipc_midi_ports(0,op,q,n,r,size).status==SYSCALL_EINVAL);
    assert(ipc_midi_ports(0,op,q,length,r,size-1).status==SYSCALL_ENOBUFS);
  }
  assert(ipc_midi_ports(0,(1ULL<<32)|13,q,16,r,32).status==SYSCALL_ENOSYS);
  q[12]=1;assert(ipc_midi_ports(0,13,q,16,r,32).status==SYSCALL_EINVAL);
  memset(q,0,sizeof(q));q[0]=33;
  assert(ipc_midi_ports(0,9,q,8,r,128).status==SYSCALL_EINVAL);
  q[0]=0;assert(ipc_midi_ports(0,9,q,8,r,128).status==SYSCALL_EINVAL);
  q[0]=1;q[4]=1;assert(ipc_midi_ports(0,8,q,8,r,128).status==SYSCALL_EINVAL);
  memset(q,0,sizeof(q));q[0]=1;q[8]=1;q[20]=1;
  assert(ipc_midi_ports(0,11,q,24,r,128).status==SYSCALL_EINVAL);
  q[20]=0;q[16]=2;
  assert(ipc_midi_ports(0,11,q,24,r,128).status==SYSCALL_EINVAL);
  q[16]=0;q[12]=16;
  assert(ipc_midi_ports(0,11,q,24,r,128).status==SYSCALL_EINVAL);
  memset(q,0,sizeof(q));q[0]=1;q[9]=1;q[12]=3;
  assert(ipc_midi_ports(0,10,q,32,r,128).status==SYSCALL_EINVAL);
  memset(q,0,sizeof(q));q[0]=1;q[8]=1;q[12]=3;q[18]=1;
  assert(ipc_midi_ports(0,10,q,32,r,128).status==SYSCALL_EINVAL);
  end();assert(resource_serial==serial_before && !memcmp(before,resources,sizeof(resources)));
  assert(!memcmp(definitions_before,ports,sizeof(ports)) &&
      next_definition_serial==definition_serial_before && next_open_token==token_before);
  assert(orgos_midi_bind(1,0,generation+1,0,0).result==IPC_MIDI_STALE);
}
static char output_text[8192];static size_t used;static bool output_failure;
static bool output(const char *s,size_t n) {
  if (output_failure) return false;
  assert(used+n<sizeof(output_text));memcpy(output_text+used,s,n);used+=n;output_text[used]=0;return true;
}
// This fixture exercises port/resource/work grammar, not observation queries.
console_command_result_t console_midi_observations(const char *args,
    console_command_output_t out) { (void)args;(void)out;assert(false);return COMMAND_UNHANDLED; }
static void command(const char *args,console_command_result_t expected) {
  used=0;output_text[0]=0;
  assert(console_midi_observe(args,output)==expected);
}
int main(void) {
  for (unsigned int i=0;i<PROCESS_CAPACITY;i++) contexts[i]=(el0_context_info_t){.instance=10+i,
    .state=EL0_CONTEXT_READY,.workload=EL0_WORKLOAD_APPLICATION,.lifetime=EL0_INSTANCE_LIVE};
  orgos_midi_key_t key={.root=1,.hub=3,.vendor=0x1234,.product=0x5678,.cable=0,.direction=0};
  assert(orgos_midi_define(1,0,&key).call.status==SYSCALL_EACCES);
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)) &&
      application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)) &&
      usb_hardware_authority_grant(test_reference(0)) &&
          application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)) &&
      system_msi_authority_grant(test_reference(0)) &&
          system_irq_authority_grant(test_reference(0)) &&
      system_audit_authority_grant(test_reference(0)));
  assert(orgos_midi_define(1,0,&key).call.status==SYSCALL_EACCES);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,10);application_authority_revoke(APPLICATION_GRANT_MIDI_POLICY,0,10);
  usb_hardware_authority_revoke(0,10);application_authority_revoke(APPLICATION_GRANT_USB_POLICY,0,10);system_authority_revoke(0,10);
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,test_reference(0)));malformed();
  // Provision all 32 native endpoints using real generation-qualified binding.
  for (uint32_t id=1;id<=32;id++) {
    orgos_midi_definition_result_t r=orgos_midi_bind(id,0,generation,(id-1)%16,id>16);
    assert(!r.call.status && r.valid && r.info.bound);
  }
  assert(orgos_midi_definition_next(32).result==IPC_MIDI_EMPTY);
  uint32_t retained_serial=get(32).serial;
  assert(!midi_port_definition_retain(32,retained_serial+1));
  assert(midi_port_definition_retain(32,retained_serial));
  assert(midi_port_undefine(32)==MIDI_STATUS_BUSY);
  assert(!midi_port_definition_release(32,retained_serial+1));
  assert(midi_port_definition_retained(32,retained_serial));
  assert(midi_port_definition_release(32,retained_serial));
  assert(!midi_port_definition_release(32,retained_serial));
  command("port list",COMMAND_CONTINUE);assert(strstr(output_text,"BOUND"));
  command("port status 1",COMMAND_CONTINUE);assert(strstr(output_text,"serial"));
  command("port change 1",COMMAND_CONTINUE);
  uint64_t before_parse=resource_serial;
  const char *invalid[]={"port open 1 junk","port clear 1 junk",
    "port close resource 0","port bind 1 in 1 16","port bind 33 out 1 0",
    "port dequeue 1 junk","port resource 0","port list junk"};
  for (unsigned int n=0;n<sizeof(invalid)/sizeof(invalid[0]);n++) {
    command(invalid[n],COMMAND_CONTINUE);assert(resource_serial==before_parse);
  }
  command("port open 1",COMMAND_CONTINUE);assert(strstr(output_text,"Acquired resource"));
  printf("Native command rendering (modeled USB/context, not target EL0):\n%s",output_text);
  command("port clear 1",COMMAND_CONTINUE);assert(strstr(output_text,"BUSY"));
  command("port resources",COMMAND_CONTINUE);assert(strstr(output_text,"Resource"));
  command("port close 1",COMMAND_CONTINUE);assert(strstr(output_text,"Released resource"));
  orgos_midi_definition_t first=get(1);
  assert(orgos_midi_definition_get(1,first.serial+1).result==IPC_MIDI_STALE);
  assert(orgos_midi_open(1,first.serial,generation+1).result==IPC_MIDI_STALE);
  assert(orgos_midi_remove(1,first.serial+1).result==IPC_MIDI_STALE);
  assert(orgos_midi_bind(1,0,generation,0,0).result==IPC_MIDI_BUSY);
  orgos_midi_definition_t again=get(1);
  assert(first.pending_changes==again.pending_changes);
  orgos_midi_change_result_t change=orgos_midi_change_dequeue(1,first.serial);
  assert(!change.call.status && change.valid);
  assert(get(1).pending_changes+1==first.pending_changes);
  // Ordinary owner needs no administrative permission to acquire definitions.
  sender=1;uint64_t input=open_port(1), output_id=open_port(17);
  assert(rx_starts==1);
  assert(orgos_midi_remove(1,first.serial).call.status==SYSCALL_EACCES);
  assert(orgos_midi_change_dequeue(1,first.serial).call.status==SYSCALL_EACCES);
  packet(0,42);
  orgos_midi_resource_t ri=inspect(input,IPC_MIDI_OK);
  assert(ri.queue_valid && ri.queue_depth==1 && ri.queue_capacity==64);
  assert(!inspect(output_id,IPC_MIDI_OK).queue_valid);
  sender=0;
  assert(orgos_midi_resource_get(input).call.status==SYSCALL_EACCES);
  assert(orgos_midi_close(input).call.status==SYSCALL_EACCES);
  assert(orgos_midi_remove(1,first.serial).result==IPC_MIDI_BUSY);
  assert(midi_port_undefine(1)==MIDI_STATUS_BUSY); // EL1 cannot destroy public retired evidence.
  assert(orgos_midi_open(1,first.serial,generation).result==IPC_MIDI_BUSY);
  sender=1;
  // Accepted native output remains queued after public permission closes.
  midi_port_handle_t out_handle={0};
  for (unsigned int i=0;i<64;i++) if (resources[i].id==output_id) out_handle=resources[i].handle;
  midi_short_message_t message={.status=0xb0,.data={0x66,5},.length=3};
  assert(midi_port_write(&out_handle,&message)==MIDI_STATUS_OK);
  midi_port_sysex_t session={0};
  assert(midi_port_sysex_begin(&out_handle,&session)==MIDI_STATUS_OK);
  uint64_t other_output=open_port(18);
  close_resource(other_output);
  midi_port_sysex_info_t original_claim;
  assert(midi_port_sysex_get_info(&session,&original_claim)==MIDI_STATUS_OK &&
      original_claim.claim_present);
  assert(orgos_midi_close(output_id).result==IPC_MIDI_BUSY);
  sender=0;assert(orgos_midi_remove(17,get(17).serial).result==IPC_MIDI_BUSY);
  sender=1;assert(midi_port_sysex_cancel(&session)==MIDI_STATUS_OK);
  midi_output_info_t queued_before,out_info;
  assert(midi_output_get_info(generation,&queued_before) && queued_before.queue_depth);
  close_resource(output_id);
  assert(midi_output_get_info(generation,&out_info) &&
      out_info.queue_depth==queued_before.queue_depth &&
      out_info.accepted==queued_before.accepted &&
      out_info.in_flight==queued_before.in_flight &&
      out_info.confirmed==queued_before.confirmed);
  assert(inspect(input,IPC_MIDI_OK).queue_depth==1);
  assert(orgos_midi_close(output_id).result==IPC_MIDI_STALE);
  // Production retirement tags events with the original native open token.
  connected=false;midi_ports_usb_service();
  ri=inspect(input,IPC_MIDI_DISCONNECTED);assert(ri.retired_depth==1 && !ri.queue_valid);
  connected=true;generation++;rx_running=false;subscription=false;midi_ports_usb_service();
  uint64_t replacement=open_port(1);
  ri=inspect(input,IPC_MIDI_DISCONNECTED);assert(ri.retired_depth==1 && ri.generation==1);
  assert(inspect(replacement,IPC_MIDI_OK).retired_depth==0);
  bool ready=false, wait_failed=false;
  midi_resources_wait_ready(test_reference(sender),input,&ready,&wait_failed);
  assert(ready && !wait_failed && claim<0);
  midi_resources_wait_ready(test_reference(sender),replacement,&ready,&wait_failed);
  assert(!ready && !wait_failed); // Another open's retired input is not readable.
  command("port close 1",COMMAND_CONTINUE);
  assert(strstr(output_text,"one matching resource"));
  close_resource(input);assert(inspect(replacement,IPC_MIDI_OK).id==replacement);
  close_resource(replacement);
  // Preserve actual retired events until the original open reads or closes.
  input=open_port(1);packet(0,77);connected=false;midi_ports_usb_service();
  midi_port_handle_t original={0};
  for (unsigned int i=0;i<64;i++) if (resources[i].id==input) original=resources[i].handle;
  midi_port_event_t event;
  assert(midi_port_read(&original,&event)==MIDI_STATUS_OK && event.event.message.data[1]==77);
  assert(midi_port_read(&original,&event)==MIDI_STATUS_DISCONNECTED);
  close_resource(input);
  // Finite retirement storage preserves older accepted events and accounts
  // for newer events that do not fit, without mixing original open tokens.
  connected=true;generation++;rx_running=false;subscription=false;midi_ports_usb_service();
  uint64_t history_a=open_port(1);
  for (unsigned int n=0;n<64;n++) packet(0,n);
  connected=false;midi_ports_usb_service();
  connected=true;generation++;rx_running=false;subscription=false;midi_ports_usb_service();
  uint64_t history_b=open_port(1);
  for (unsigned int n=0;n<64;n++) packet(0,n);
  connected=false;midi_ports_usb_service();
  orgos_midi_resource_t history_info=inspect(history_a,IPC_MIDI_DISCONNECTED);
  assert(history_info.retired_depth==64 && history_info.retirement_accounting_valid &&
      history_info.definition_retired_dropped==63);
  assert(inspect(history_b,IPC_MIDI_DISCONNECTED).retired_depth==1);
  close_resource(history_a);
  assert(inspect(history_b,IPC_MIDI_DISCONNECTED).retired_depth==1);
  close_resource(history_b);
  // Actual native registry can report unbound and ambiguous definitions.
  sender=0;assert(orgos_midi_remove(1,get(1).serial).valid);
  orgos_midi_definition_result_t created=orgos_midi_define(1,0,&key);
  assert(created.valid && !created.info.bound && created.info.serial!=first.serial);
  assert(orgos_midi_remove(1,first.serial).result==IPC_MIDI_STALE);
  assert(orgos_midi_definition_get(1,first.serial).result==IPC_MIDI_STALE);
  assert(orgos_midi_open(1,created.info.serial,0).result==IPC_MIDI_UNBOUND);
  midi_port_device_t duplicate[2]={{.generation=3,.slot_id=1,.root_port=1,.hub_port=3,
    .vendor_id=0x1234,.product_id=0x5678,.in_cables=16,.out_cables=16}};
  duplicate[1]=duplicate[0];duplicate[1].generation=4;
  assert(midi_ports_reconcile(duplicate,2));midi_port_io_service();
  assert(get(1).binding==IPC_MIDI_BINDING_AMBIGUOUS);
  assert(orgos_midi_open(1,get(1).serial,0).result==IPC_MIDI_AMBIGUOUS);
  // Shared transition history keeps newest eight and reports displaced ones.
  for (unsigned int n=0;n<12;n++) {
    assert(midi_ports_reconcile(n%2 ? duplicate : NULL,n%2 ? 2 : 0));
    midi_port_io_service();
  }
  orgos_midi_definition_t history=get(1);
  assert(history.pending_changes==8 && history.changes_dropped);
  assert(get(1).pending_changes==history.pending_changes);
  connected=true;generation++;rx_running=false;subscription=false;midi_ports_usb_service();
  // Fill per-instance 32 slots and global 64 with retained original opens.
  uint64_t ids[2][32];
  for (unsigned int owner=0;owner<2;owner++) {
    sender=owner;
    for (uint32_t id=1;id<=32;id++) ids[owner][id-1]=open_port(id);
    assert(orgos_midi_open(1,get(1).serial,generation).result==IPC_MIDI_INSTANCE_FULL);
    if (!owner) {
      connected=false;midi_ports_usb_service();connected=true;generation++;
      rx_running=false;subscription=false;midi_ports_usb_service();
    }
  }
  assert(resource_serial>=64);
  midi_output_loss_info_t losses;
  assert(midi_output_loss_get_info(&losses) && losses.not_submitted &&
      !losses.submitted_unconfirmed);
  // A third genuine owner reaches the unchanged global table limit while
  // remaining below its own independent per-instance allowance.
  sender=PROCESS_CAPACITY-1U;
  assert(orgos_midi_open(1,get(1).serial,generation).result==IPC_MIDI_TABLE_FULL);
  for (unsigned int owner=0;owner<2;owner++) {
    sender=owner;for (unsigned int n=0;n<32;n++) close_resource(ids[owner][n]);
    if (!owner) {
      sender=1;
      for (unsigned int n=0;n<32;n++) inspect(ids[1][n],IPC_MIDI_OK);
    }
  }
  // Failed/lost reply publication never loses the trusted association.
  sender=1;first=get(1);lost_reply=true;
  assert(orgos_midi_open(1,first.serial,generation).call.status==SYSCALL_EFAULT);
  lost_reply=false;
  orgos_midi_resource_result_t found=orgos_midi_resource_next(0);
  assert(found.valid);input=found.info.id;close_resource(input);
  output_failure=true;command("port open 1",COMMAND_OUTPUT_ERROR);output_failure=false;
  found=orgos_midi_resource_next(0);assert(found.valid);input=found.info.id;
  for (unsigned int n=0;n<66;n++) packet(0,n%128);
  orgos_midi_resource_t lost=inspect(input,IPC_MIDI_DATA_LOST);
  assert(lost.queue_valid && lost.queue_depth==64 && lost.data_lost &&
      lost.overflow && lost.dropped && lost.open_us && lost.inspect_us);
  // Revoke has no native side effects; root/claim boundaries gate cleanup.
  uint64_t retired_id=input;
  midi_resources_revoke(1,11);
  midi_resources_wait_ready(test_reference(1),retired_id,&ready,&wait_failed);
  assert(!ready && wait_failed && claim<0);
  assert(midi_resources_status(1,11)==INSTANCE_RECLAIM_PENDING);
  begin(1);midi_resources_step();end();assert(resources[0].id);
  current_root=0x2000;midi_resources_step();current_root=0x1000;
  assert(midi_resources_status(1,11)==INSTANCE_RECLAIM_PENDING);
  reject_unsubscribe=true;midi_resources_step();
  assert(midi_resources_status(1,11)==INSTANCE_RECLAIM_BLOCKED);
  reject_unsubscribe=false;midi_resources_step();
  assert(midi_resources_status(1,11)==INSTANCE_RECLAIM_COMPLETE);
  // Replacement instances cannot use old IDs/grants; old cleanup is harmless.
  sender=0;application_authority_revoke(APPLICATION_GRANT_MIDI_PROVISION,0,10);contexts[0].instance=12;
  assert(orgos_midi_remove(1,get(1).serial).call.status==SYSCALL_EACCES);
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,test_reference(0)));application_authority_revoke(APPLICATION_GRANT_MIDI_PROVISION,0,10);
  input=open_port(1);
  assert(input!=retired_id && orgos_midi_close(retired_id).result==IPC_MIDI_STALE);
  assert(inspect(input,IPC_MIDI_OK).id==input);
  sender=1;
  assert(orgos_midi_close(input).call.status==SYSCALL_EACCES);
  sender=0;close_resource(input);
  // Canonical decoder checks for new validity/header/identity/queue fields.
  for (unsigned int n=0;n<3;n++) {
    static const size_t offsets[]={0,8+8*8,8+10*8};
    static const uint64_t values[]={2ULL<<32,3,2};
    corrupt_offset=offsets[n];corrupt_value=values[n];
    assert(orgos_midi_definition_get(1,0).call.bad_reply);
  }
  corrupt_offset=SIZE_MAX;
  uint32_t saved_token=next_open_token;
  next_open_token=UINT32_MAX;
  input=open_port(1);assert(next_open_token==0);close_resource(input);
  uint64_t serial_before=resource_serial;
  assert(orgos_midi_open(1,get(1).serial,generation).result==IPC_MIDI_FAILED);
  assert(resource_serial==serial_before);
  next_open_token=saved_token;
  uint64_t saved=resource_serial;resource_serial=UINT64_MAX;
  assert(orgos_midi_open(1,get(1).serial,generation).result==IPC_MIDI_ID_EXHAUSTED);
  resource_serial=saved;
  command("port clear 1",COMMAND_CONTINUE);
  assert(orgos_midi_definition_get(1,0).result==IPC_MIDI_NOT_DEFINED);
  char bind_args[64];snprintf(bind_args,sizeof(bind_args),"port bind 1 in %u 0",generation);
  command(bind_args,COMMAND_CONTINUE);assert(strstr(output_text,"BOUND"));
  command("port clear 1",COMMAND_CONTINUE);
  next_definition_serial=UINT32_MAX;
  assert(orgos_midi_define(1,0,&key).info.serial==UINT32_MAX);
  assert(!next_definition_serial);
  assert(orgos_midi_remove(1,UINT32_MAX).valid);
  assert(orgos_midi_define(1,0,&key).result==IPC_MIDI_FAILED);
  puts("MIDI resources: PASS (production table/registry/native ownership/retirement/IPC/client/console, 64/32 limits)");
  puts("USB/controller/context edges modeled; no target EL0, DMA, external MIDI or SysEx death-cleanup claim.");
  return 0;
}
