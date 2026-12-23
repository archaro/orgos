// Fixed native policy procedures: real handlers, grants, clients and EL0
// presentation; context entry and subsystem/hardware outcomes are modeled.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <orgos/ipc.h>
#include <orgos/usb.h>
#include <orgos/midi.h>
#include <orgos/system.h>
#include "ipc_internal.h"
#include "el0_context.h"
#include "usb.h"
#include "midi_auto.h"
#include "usb_policy_authority.h"
#include "usb_hardware_authority.h"
#include "midi_policy_authority.h"
#include "midi_provision_authority.h"
#include "system_authority.h"
#include "memory_observation_authority.h"
#include "../userspace/applications/console/usb_midi_commands.h"
#include "../userspace/applications/console/system_commands.h"

static el0_context_info_t contexts[2];
static int claim=-1, corrupt=-1, length_delta;
static unsigned int sender, usb_sets, midi_sets, msi_sets, failure;
static unsigned char corruption;
static usb_auto_enum_info_t usb_auto={.enabled=true,.attempts=9};
static midi_auto_info_t midi_auto={.enabled=true,.attempts=5,.started=1,
  .output_started=1,.last_generation=7,.input_pending=1};
static usb_msi_mode_info_t mode;
static bool available=true, force_transport;
static orgos_ipc_result_t transport;

bool el0_context_get_info(unsigned int id,el0_context_info_t *info) {
  if(id>=2)return false;*info=contexts[id];return true;
}
bool el0_context_instance_live(unsigned int id,uint64_t instance) {
  return id<2 && instance && contexts[id].instance==instance &&
      contexts[id].lifetime==EL0_INSTANCE_LIVE;
}
bool el0_context_foreground_quiescent(void) {return claim<0;}
bool el0_context_user_memory_ready(unsigned int id) {
  return id<2 && contexts[id].lifetime==EL0_INSTANCE_LIVE;
}
bool el0_context_syscall_owned(unsigned int id) {return claim==(int)id;}
bool usb_auto_enum_get_info(usb_auto_enum_info_t *info) {*info=usb_auto;return true;}
void usb_auto_enum_set_enabled(bool enabled) {
  usb_sets++;usb_auto.enabled=enabled;if(enabled)usb_auto.pending=true;
}
bool midi_auto_get_info(midi_auto_info_t *info) {*info=midi_auto;return true;}
void midi_auto_set_enabled(bool enabled) {midi_sets++;midi_auto.enabled=enabled;}
bool usb_service_available(void) {return available;}
bool usb_msi_mode_get_info(usb_msi_mode_info_t *info) {*info=mode;return true;}
bool usb_msi_mode_set(bool enabled) {
  assert(claim>=0);msi_sets++;
  if(!enabled && !mode.enabled)return true;
  if(enabled && (mode.enabled || !available))return false;
  if(failure) {
    mode.enabled=false;mode.faulted=true;mode.failures++;mode.fault_stage=14;
    if(failure==2) {mode.disarm_failed=true;available=false;}
    return false;
  }
  mode.enabled=enabled;mode.faulted=false;return true;
}
static ipc_result_t dispatch(unsigned int id,uint64_t endpoint,uint64_t op,
    const unsigned char *q,size_t n,unsigned char *r,size_t cap) {
  if(endpoint==4)return ipc_usb(id,op,q,n,r,cap);
  if(endpoint==7)return ipc_midi_policy(id,op,q,n,r,cap);
  if(endpoint==6 && op==IPC_SYSTEM_SET_MSI_MODE)
    return ipc_system_msi_policy(id,q,n,r,cap);
  return (ipc_result_t){SYSCALL_ENOSYS,0};
}
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint,uint64_t op,
    const void *q,size_t n,void *r,size_t cap) {
  if(force_transport)return transport;
  assert(claim<0);claim=(int)sender;contexts[sender].state=EL0_CONTEXT_SYSCALL;
  ipc_result_t result=dispatch(sender,endpoint,op,q,n,r,cap);
  claim=-1;contexts[sender].state=EL0_CONTEXT_YIELDED;
  if(!result.status && corrupt>=0 && (size_t)corrupt<result.length)
    ((unsigned char *)r)[corrupt]=corruption;
  return (orgos_ipc_result_t){result.status,result.length+length_delta};
}
static void reset_grants(void) {
  for(unsigned int id=0;id<2;id++) {
    usb_policy_authority_revoke(id,contexts[id].instance);
    usb_hardware_authority_revoke(id,contexts[id].instance);
    midi_policy_authority_revoke(id,contexts[id].instance);
    midi_provision_authority_revoke(id,contexts[id].instance);
    system_authority_revoke(id,contexts[id].instance);
    memory_observation_authority_revoke(id,contexts[id].instance);
    contexts[id].state=EL0_CONTEXT_READY;
  }
}
static void expect_denied(void) {
  unsigned int a=usb_sets,b=midi_sets,c=msi_sets;
  assert(orgos_usb_set_auto_enabled(false)==SYSCALL_EACCES);
  assert(orgos_midi_set_auto_enabled(false).call.status==SYSCALL_EACCES);
  assert(orgos_system_set_msi_mode(false).call.status==SYSCALL_EACCES);
  assert(a==usb_sets && b==midi_sets && c==msi_sets);
}
static void malformed(unsigned int endpoint,uint64_t op,size_t size) {
  unsigned char q[16]={1},reply[258],before[258];
  memset(reply,0xa5,sizeof(reply));memcpy(before,reply,sizeof(reply));
  claim=0;contexts[0].state=EL0_CONTEXT_SYSCALL;
  unsigned int a=usb_sets,b=midi_sets,c=msi_sets;
  for(size_t n=0;n<=16;n++) {
    if(n==8)continue;
    ipc_result_t r=dispatch(0,endpoint,op,q,n,reply+1,size);
    assert(r.status==SYSCALL_EINVAL && !r.length);
  }
  for(unsigned int i=0;i<8;i++) {
    q[i]=i==0?2:1;
    ipc_result_t r=dispatch(0,endpoint,op,q,8,reply+1,size);
    assert(r.status==SYSCALL_EINVAL && !r.length);q[i]=i==0?1:0;
  }
  ipc_result_t r=dispatch(0,endpoint,op,q,8,reply+1,size-1);
  assert(r.status==SYSCALL_ENOBUFS && !r.length);
  r=dispatch(0,endpoint,op|(1ULL<<32),q,8,reply+1,size);
  assert(r.status==SYSCALL_ENOSYS && !r.length);
  assert(!memcmp(reply,before,sizeof(reply)) && a==usb_sets && b==midi_sets && c==msi_sets);
  claim=-1;contexts[0].state=EL0_CONTEXT_READY;
}
static char output[16384];
static size_t used;
static bool fail_output;
static bool emit(const char *s,size_t n) {
  if(fail_output)return false;
  assert(used+n<sizeof(output));memcpy(output+used,s,n);used+=n;output[used]=0;return true;
}
console_command_result_t console_usb_auto(const char *s,console_command_output_t out) {
  (void)s;(void)out;return COMMAND_CONTINUE;
}
static void launch_checks(void);
int main(void) {
  for(unsigned int id=0;id<2;id++)contexts[id]=(el0_context_info_t){
    .state=EL0_CONTEXT_READY,.workload=EL0_WORKLOAD_APPLICATION,
    .lifetime=EL0_INSTANCE_LIVE,.instance=10+id};
  assert(orgos_midi_get_auto_status().info.input_started==1);
  assert(orgos_midi_get_auto_detail().call.status==SYSCALL_EACCES);
  expect_denied();
  contexts[0].workload=EL0_WORKLOAD_DIAGNOSTIC;
  assert(!midi_policy_authority_grant(0) && !system_msi_authority_grant(0));
  assert(orgos_midi_get_auto_status().call.status==SYSCALL_EACCES);
  contexts[0].workload=EL0_WORKLOAD_APPLICATION;
  assert(memory_observation_authority_grant(0));
  assert(orgos_midi_get_auto_detail().last_generation==7);
  expect_denied();reset_grants();
  assert(system_irq_authority_grant(0) && system_audit_authority_grant(0));
  expect_denied();reset_grants();
  assert(usb_policy_authority_grant(0));
  assert(orgos_usb_set_auto_enabled(false)==SYSCALL_OK && !usb_auto.enabled);
  assert(orgos_midi_set_auto_enabled(false).call.status==SYSCALL_EACCES);
  assert(orgos_system_set_msi_mode(false).call.status==SYSCALL_EACCES);reset_grants();
  assert(midi_policy_authority_grant(0));
  assert(orgos_midi_set_auto_enabled(false).result==OBS_PRESENT);
  assert(orgos_midi_get_auto_detail().call.status==SYSCALL_EACCES);
  assert(!midi_auto.enabled && midi_auto.started==1 && midi_auto.output_started==1 &&
      midi_auto.input_pending==1);
  assert(orgos_system_set_msi_mode(false).call.status==SYSCALL_EACCES);
  assert(orgos_usb_set_auto_enabled(false)==SYSCALL_EACCES);
  sender=1;expect_denied();sender=0;reset_grants();
  assert(system_msi_authority_grant(0));
  assert(orgos_system_set_msi_mode(true).info.outcome==IPC_SYSTEM_MSI_ENABLED);
  assert(orgos_system_set_msi_mode(true).info.outcome==IPC_SYSTEM_MSI_REJECTED);
  assert(orgos_system_set_msi_mode(false).info.outcome==IPC_SYSTEM_MSI_DISABLED_VERIFIED);
  assert(orgos_system_set_msi_mode(false).info.outcome==IPC_SYSTEM_MSI_ALREADY_DISABLED);
  assert(orgos_midi_set_auto_enabled(true).call.status==SYSCALL_EACCES);
  assert(orgos_usb_set_auto_enabled(true)==SYSCALL_EACCES);
  reset_grants();assert(midi_policy_authority_grant(0) && system_msi_authority_grant(0));
  malformed(7,IPC_MIDI_SET_AUTO_ENABLED,IPC_MIDI_SET_AUTO_ENABLED_SIZE);
  malformed(6,IPC_SYSTEM_SET_MSI_MODE,IPC_SYSTEM_SET_MSI_MODE_SIZE);
  available=false;
  assert(orgos_system_set_msi_mode(true).info.outcome==IPC_SYSTEM_MSI_REJECTED);
  available=true;
  failure=1;
  assert(orgos_system_set_msi_mode(true).info.outcome==IPC_SYSTEM_MSI_FAILED);
  failure=2;
  assert(orgos_system_set_msi_mode(true).info.outcome==IPC_SYSTEM_MSI_UNCERTAIN);
  assert(orgos_system_set_msi_mode(false).info.outcome==IPC_SYSTEM_MSI_UNCERTAIN);
  failure=0;mode=(usb_msi_mode_info_t){0};available=true;
  corrupt=4;corruption=1;
  assert(orgos_system_set_msi_mode(false).call.bad_reply);
  assert(orgos_midi_get_auto_status().call.bad_reply);
  corrupt=16;corruption=2;assert(orgos_system_set_msi_mode(false).call.bad_reply);
  corrupt=8;corruption=2;assert(orgos_midi_get_auto_status().call.bad_reply);
  corrupt=-1;length_delta=1;assert(orgos_midi_get_auto_status().call.bad_reply);
  assert(orgos_system_set_msi_mode(false).call.bad_reply);length_delta=0;
  force_transport=true;transport=(orgos_ipc_result_t){SYSCALL_EFAULT,0};
  assert(orgos_system_set_msi_mode(false).call.status==SYSCALL_EFAULT);
  transport.length=1;assert(orgos_system_set_msi_mode(false).call.bad_reply);force_transport=false;
  assert(console_midi_observe("auto off",emit)==COMMAND_CONTINUE);
  assert(strstr(output,"existing owners"));
  assert(console_system_pci("msi mode on",emit)==COMMAND_CONTINUE);
  assert(mode.enabled && strstr(output,"MSI request ON: enabled"));
  unsigned int count=midi_sets;
  assert(console_midi_observe("auto off extra",emit)==COMMAND_CONTINUE && count==midi_sets);
  count=msi_sets;
  assert(console_system_pci("msi mode off extra",emit)==COMMAND_CONTINUE && count==msi_sets);
  fail_output=true;
  assert(console_midi_observe("auto on",emit)==COMMAND_OUTPUT_ERROR && midi_auto.enabled);
  assert(console_system_pci("msi mode off",emit)==COMMAND_OUTPUT_ERROR && !mode.enabled);
  fail_output=false;
  printf("Native EL0 output (modeled subsystem state):\n%s",output);
  {
    reset_grants();
    assert(midi_policy_authority_grant(0) && system_msi_authority_grant(0));
    assert(orgos_midi_set_auto_enabled(true).result==OBS_PRESENT);
    assert(orgos_system_set_msi_mode(true).info.outcome==IPC_SYSTEM_MSI_ENABLED);
    uint64_t old=contexts[0].instance;
    contexts[0].lifetime=EL0_INSTANCE_TERMINATED;expect_denied();
    midi_policy_authority_revoke(0,old);system_authority_revoke(0,old);
    assert(midi_auto.enabled && mode.enabled); // No rollback on revocation.
    contexts[0].instance++;contexts[0].lifetime=EL0_INSTANCE_LIVE;
    contexts[0].state=EL0_CONTEXT_READY;expect_denied();
    assert(midi_auto.enabled && mode.enabled);
    mode.enabled=false;
  }
  launch_checks();
  puts("Policy: grants/protocol/outcomes/persistence/trusted launch/EL0 rendering PASS");
}

uint64_t timer_now_us(void) {static uint64_t tick;return ++tick;}

// Actual trusted launch path: transactional grant setup and exact cleanup.
bool development_console_start(unsigned int id) {
  return el0_context_start_application(id);
}
#include "../src/console_session.c"
static bool terminal_denied;
static terminal_info_t terminal_owner;
terminal_info_t terminal_get_info(void) {return terminal_owner;}
bool terminal_request_grant(unsigned int id) {
  if(terminal_denied)return false;
  terminal_owner=(terminal_info_t){.state=TERMINAL_GRANT_PENDING,
    .context_id=id,.instance=contexts[id].instance};return true;
}
bool el0_context_start_application(unsigned int id) {
  static uint64_t instance=1000;
  if(id>=2 || claim>=0 || contexts[id].state!=EL0_CONTEXT_EMPTY)return false;
  contexts[id]=(el0_context_info_t){.state=EL0_CONTEXT_READY,
    .workload=EL0_WORKLOAD_APPLICATION,.instance=++instance,
    .lifetime=EL0_INSTANCE_LIVE};return true;
}
bool el0_context_reset(unsigned int id) {
  if(id>=2 || claim>=0)return false;
  usb_policy_authority_revoke(id,contexts[id].instance);
  usb_hardware_authority_revoke(id,contexts[id].instance);
  midi_policy_authority_revoke(id,contexts[id].instance);
  midi_provision_authority_revoke(id,contexts[id].instance);
  system_authority_revoke(id,contexts[id].instance);
  memory_observation_authority_revoke(id,contexts[id].instance);
  contexts[id]=(el0_context_info_t){0};return true;
}
static void launch_checks(void) {
  reset_grants();assert(el0_context_reset(0) && el0_context_reset(1));
  terminal_owner=(terminal_info_t){.state=TERMINAL_KERNEL};
  unsigned int a=usb_sets,b=midi_sets,c=msi_sets;
  assert(el0_context_start_application(1) && midi_provision_authority_grant(1));
  assert(console_session_launch(0,true,true,true,true,true,true,true,true)==
      CONSOLE_SESSION_MIDI_PROVISION_GRANT_FAILED);
  assert(contexts[0].state==EL0_CONTEXT_EMPTY);
  claim=1;contexts[1].state=EL0_CONTEXT_SYSCALL;
  assert(midi_provision_authority_authorized(1));
  claim=-1;assert(el0_context_reset(1));
  assert(el0_context_start_application(1) && usb_hardware_authority_grant(1));
  assert(console_session_launch(0,true,true,true,true,true,true,true,false)==
      CONSOLE_SESSION_USB_HARDWARE_GRANT_FAILED);
  assert(contexts[0].state==EL0_CONTEXT_EMPTY);
  claim=1;contexts[1].state=EL0_CONTEXT_SYSCALL;
  assert(usb_hardware_authority_authorized(1));
  claim=-1;assert(el0_context_reset(1));
  assert(el0_context_start_application(1) && system_msi_authority_grant(1));
  assert(console_session_launch(0,true,true,true,true,true,true,false,false)==
      CONSOLE_SESSION_MSI_GRANT_FAILED);
  assert(contexts[0].state==EL0_CONTEXT_EMPTY);
  claim=1;contexts[1].state=EL0_CONTEXT_SYSCALL;
  assert(system_msi_authority_authorized(1) && !midi_policy_authority_authorized(1));
  claim=-1;assert(el0_context_reset(1));
  terminal_denied=true;
  assert(console_session_launch(0,true,true,true,true,true,true,true,true)==
      CONSOLE_SESSION_GRANT_FAILED);
  assert(contexts[0].state==EL0_CONTEXT_EMPTY);
  terminal_denied=false;
  assert(console_session_launch(0,false,false,false,false,false,false,false,false)==CONSOLE_SESSION_STARTED);
  terminal_owner.state=TERMINAL_APPLICATION;
  used=0;output[0]=0;
  assert(console_midi_observe("auto on",emit)==COMMAND_CONTINUE);
  assert(console_system_pci("msi mode on",emit)==COMMAND_CONTINUE);
  assert(strstr(output,"MIDI attachment policy permission denied") &&
      strstr(output,"MSI configuration permission denied"));
  printf("Native ungranted EL0 output (modeled context):\n%s",output);
  expect_denied(); // A real terminal grant still confers no policy authority.
  assert(el0_context_reset(0));
  terminal_owner=(terminal_info_t){.state=TERMINAL_KERNEL};
  session.phase=SESSION_FINISHED;
  assert(console_session_launch(0,true,true,true,true,true,true,true,true)==CONSOLE_SESSION_STARTED);
  claim=0;contexts[0].state=EL0_CONTEXT_SYSCALL;
  assert(usb_policy_authority_authorized(0) && midi_policy_authority_authorized(0) &&
      system_msi_authority_authorized(0) && memory_observation_authority_authorized(0) &&
      system_irq_authority_authorized(0) && system_audit_authority_authorized(0) &&
      usb_hardware_authority_authorized(0) && midi_provision_authority_authorized(0));
  claim=-1;
  assert(a==usb_sets && b==midi_sets && c==msi_sets);
}
