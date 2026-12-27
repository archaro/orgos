#include "process_reference_model.h"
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
#include "application_authority.h"
#include "usb_hardware_authority.h"
#include "system_authority.h"
#include "instance_authority.h"
#include "../userspace/applications/console/usb_midi_commands.h"
#include "../userspace/applications/console/midi_commands.h"
#include "../userspace/applications/console/system_commands.h"

static el0_context_info_t contexts[PROCESS_CAPACITY];
static int claim=-1, corrupt=-1, length_delta;
static unsigned int sender, usb_sets, midi_sets, msi_sets, failure;
static unsigned char corruption;
static usb_auto_enum_info_t usb_auto={.enabled=true,.attempts=9};
static midi_auto_info_t midi_auto={.enabled=true,.attempts=5,.started=1,
  .output_started=1,.last_generation=7,.input_pending=1};
static usb_msi_mode_info_t mode;
static bool available=true, force_transport;
static bool memory_unready[PROCESS_CAPACITY];
static orgos_ipc_result_t transport;

bool el0_context_get_info(unsigned int id,el0_context_info_t *info) {
  if(id>=PROCESS_CAPACITY)return false;*info=contexts[id];return true;
}
bool el0_context_instance_live(unsigned int id,uint64_t instance) {
  return id<PROCESS_CAPACITY && instance && contexts[id].instance==instance &&
      contexts[id].lifetime==EL0_INSTANCE_LIVE;
}
bool el0_context_foreground_quiescent(void) {return claim<0;}
bool el0_context_user_memory_ready(unsigned int id) {
  return id<PROCESS_CAPACITY && !memory_unready[id] &&
      contexts[id].lifetime==EL0_INSTANCE_LIVE;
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
// Raw replies exercise client rejection independently of service encoding.
static bool usb_client_mode;
static unsigned char wire[20];
static size_t actual = 20;
static orgos_status_t status;
static unsigned int calls, failures;
static bool set_value;

static orgos_ipc_result_t usb_client_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t length, void *reply, size_t capacity) {
  calls++;
  if (operation == 1) {
    if (endpoint != 4 || !request || length != 1 || reply || capacity ||
        (request && ((const unsigned char *)request)[0] !=
            (set_value ? 1 : 0)))
      failures++;
    return (orgos_ipc_result_t){status, actual};
  }
  if (endpoint != 4 || operation || request || length || capacity != 20)
    failures++;
  if (capacity >= 20)
    for (unsigned int i = 0; i < 20; i++)
      ((unsigned char *)reply)[i] = wire[i];
  return (orgos_ipc_result_t){status, actual};
}

static orgos_usb_auto_result_t query(void) {
  unsigned int before = calls;
  orgos_usb_auto_result_t result = orgos_usb_get_auto_status();
  if (calls != before + 1)
    failures++;
  return result;
}

static void rejected(orgos_status_t expected) {
  orgos_usb_auto_result_t result = query();
  const orgos_usb_auto_info_t *info = &result.info;
  if (result.status != expected || info->enabled || info->pending ||
      info->last_result_valid || info->attempts || info->successes ||
      info->failures || info->last_result)
    failures++;
}

static void setter(bool enabled, orgos_status_t expected) {
  set_value = enabled;
  unsigned int before = calls;
  if (orgos_usb_set_auto_enabled(enabled) != expected || calls != before + 1)
    failures++;
}

static void usb_client_shapes(void) {
  orgos_usb_auto_result_t result = query();
  if (result.status || result.info.enabled || result.info.pending ||
      result.info.last_result_valid || result.info.attempts ||
      result.info.successes || result.info.failures || result.info.last_result)
    failures++;
  wire[0] = wire[1] = wire[2] = 1;
  for (unsigned int i = 4; i < 16; i++)
    wire[i] = 255;
  wire[16] = 0x67;
  wire[17] = 0x45;
  wire[18] = 0x23;
  wire[19] = 0x81; // Unfamiliar valid result is preserved, not rejected.
  result = query();
  if (result.status || !result.info.enabled || !result.info.pending ||
      !result.info.last_result_valid || result.info.attempts != UINT32_MAX ||
      result.info.successes != UINT32_MAX ||
      result.info.failures != UINT32_MAX ||
      result.info.last_result != UINT32_C(0x81234567))
    failures++;
  for (unsigned int i = 4; i < 8; i++)
    wire[i] = 0; // Validity survives attempts zero; no counter invariant.
  result = query();
  if (result.status || !result.info.last_result_valid || result.info.attempts)
    failures++;
  actual = 19;
  rejected(SYSCALL_EINVAL);
  actual = 21;
  rejected(SYSCALL_EINVAL);
  actual = 20;
  for (unsigned int i = 0; i < 3; i++) {
    wire[i] = 2;
    rejected(SYSCALL_EINVAL);
    wire[i] = 1;
  }
  wire[3] = 1;
  rejected(SYSCALL_EINVAL);
  wire[3] = 0;
  wire[2] = 0;
  rejected(SYSCALL_EINVAL); // Invalid last-result must be canonical zero.
  for (unsigned int i = 16; i < 20; i++)
    wire[i] = 0;
  result = query();
  if (result.status || result.info.last_result_valid ||
      result.info.last_result)
    failures++;
  wire[3] = 255; // Ordinary error takes precedence over decoding bad data.
  status = SYSCALL_EACCES;
  rejected(status);
  status = SYSCALL_ENOENT;
  rejected(status);
  status = SYSCALL_OK;
  actual = 0;
  setter(false, SYSCALL_OK);
  setter(true, SYSCALL_OK);
  status = SYSCALL_EACCES;
  actual = 1;
  setter(true, SYSCALL_EACCES);
  status = SYSCALL_OK;
  setter(false, SYSCALL_EINVAL); // Possible applied change: never retry.
  assert(!failures);
  puts("USB automatic-policy client: wire bounds/decoding/one-shot setters PASS");
}

orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint,uint64_t op,
    const void *q,size_t n,void *r,size_t cap) {
  if(usb_client_mode)return usb_client_call(endpoint,op,q,n,r,cap);
  if(force_transport)return transport;
  assert(claim<0);claim=(int)sender;contexts[sender].state=EL0_CONTEXT_SYSCALL;
  ipc_result_t result=dispatch(sender,endpoint,op,q,n,r,cap);
  claim=-1;contexts[sender].state=EL0_CONTEXT_YIELDED;
  if(!result.status && corrupt>=0 && (size_t)corrupt<result.length)
    ((unsigned char *)r)[corrupt]=corruption;
  return (orgos_ipc_result_t){result.status,result.length+length_delta};
}
static void reset_grants(void) {
  for(unsigned int id=0;id<PROCESS_CAPACITY;id++) {
    application_authority_revoke(APPLICATION_GRANT_USB_POLICY,id,contexts[id].instance);
    usb_hardware_authority_revoke(id,contexts[id].instance);
    application_authority_revoke(APPLICATION_GRANT_MIDI_POLICY,id,contexts[id].instance);
    application_authority_revoke(APPLICATION_GRANT_MIDI_PROVISION,id,contexts[id].instance);
    system_authority_revoke(id,contexts[id].instance);
    application_authority_revoke(APPLICATION_GRANT_OBSERVATION,id,contexts[id].instance);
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

static void shared_authority_lifecycle(void) {
  el0_context_info_t original[PROCESS_CAPACITY];memcpy(original,contexts,sizeof(original));
  process_ref_t owner={0};
  assert(instance_authority_grant(&owner, test_reference(0)));
  process_ref_t before=owner;
  assert(!instance_authority_grant(&owner, test_reference(1)) &&
      !memcmp(&owner,&before,sizeof(owner)));
  contexts[0].instance++;
  assert(instance_authority_stale(&owner));
  assert(!instance_authority_grant(&owner, test_reference(PROCESS_CAPACITY)) &&
      !memcmp(&owner,&before,sizeof(owner)));
  claim=1;
  assert(!instance_authority_stale(&owner));
  instance_authority_reconcile(&owner);
  assert(!instance_authority_grant(&owner, test_reference(1)) &&
      !memcmp(&owner,&before,sizeof(owner)));
  claim=-1;
  contexts[1].workload=EL0_WORKLOAD_DIAGNOSTIC;
  assert(!instance_authority_grant(&owner, test_reference(1)) &&
      !memcmp(&owner,&before,sizeof(owner)));
  contexts[1].workload=EL0_WORKLOAD_APPLICATION;
  memory_unready[1]=true;
  assert(!instance_authority_grant(&owner, test_reference(1)) &&
      !memcmp(&owner,&before,sizeof(owner)));
  memory_unready[1]=false;
  assert(instance_authority_grant(&owner, test_reference(1)) &&
      owner.slot==1 &&
      owner.instance==contexts[1].instance);
  process_ref_t replacement=owner;
  instance_authority_revoke(&owner,before.slot,before.instance);
  assert(!memcmp(&owner,&replacement,sizeof(owner)));
  memory_unready[1]=true;
  assert(instance_authority_stale(&owner));
  claim=0;instance_authority_reconcile(&owner);
  assert(!memcmp(&owner,&replacement,sizeof(owner)));
  claim=-1;instance_authority_reconcile(&owner);
  assert(!owner.instance);
  memory_unready[1]=false;
  assert(!instance_authority_stale(NULL) && !instance_authority_grant(NULL,
      test_reference(0)));
  instance_authority_reconcile(NULL);
  memcpy(contexts,original,sizeof(original));
}

static void independent_domains(void) {
  const struct {
    bool (*grant)(process_ref_t);
    bool (*authorized)(unsigned int);
    application_grant_t passive;
  } domains[] = {
    {NULL,NULL,APPLICATION_GRANT_USB_POLICY},
    {NULL,NULL,APPLICATION_GRANT_OBSERVATION},
    {system_irq_authority_grant,system_irq_authority_authorized,APPLICATION_GRANT_COUNT},
    {system_audit_authority_grant,system_audit_authority_authorized,APPLICATION_GRANT_COUNT},
    {NULL,NULL,APPLICATION_GRANT_MIDI_POLICY},
    {system_msi_authority_grant,system_msi_authority_authorized,APPLICATION_GRANT_COUNT},
    {usb_hardware_authority_grant,usb_hardware_authority_authorized,APPLICATION_GRANT_COUNT},
    {NULL,NULL,APPLICATION_GRANT_MIDI_PROVISION}
  };
  for (unsigned int i=0;i<sizeof(domains)/sizeof(domains[0]);i++) {
    assert((domains[i].grant ? domains[i].grant(test_reference(i%2)) :
        application_authority_grant(domains[i].passive,test_reference(i%2))));
    assert(!(domains[i].grant ? domains[i].grant(test_reference(1-i%2)) :
        application_authority_grant(domains[i].passive,test_reference(1-i%2))));
  }
  for (unsigned int id=0;id<PROCESS_CAPACITY;id++) {
    claim=(int)id;contexts[id].state=EL0_CONTEXT_SYSCALL;
    for (unsigned int i=0;i<sizeof(domains)/sizeof(domains[0]);i++)
      assert((domains[i].authorized ? domains[i].authorized(id) :
          application_authority_authorized(domains[i].passive,id))==(i%2==id));
    contexts[id].state=EL0_CONTEXT_READY;
  }
  claim=-1;reset_grants();
}

int main(void) {
  usb_client_mode=true;usb_client_shapes();usb_client_mode=false;
  for(unsigned int id=0;id<PROCESS_CAPACITY;id++)contexts[id]=(el0_context_info_t){
    .state=EL0_CONTEXT_READY,.workload=EL0_WORKLOAD_APPLICATION,
    .lifetime=EL0_INSTANCE_LIVE,.instance=10+id};
  shared_authority_lifecycle();
  independent_domains();
  assert(orgos_midi_get_auto_status().info.input_started==1);
  assert(orgos_midi_get_auto_detail().call.status==SYSCALL_EACCES);
  expect_denied();
  contexts[0].workload=EL0_WORKLOAD_DIAGNOSTIC;
  assert(!application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)) &&
      !system_msi_authority_grant(test_reference(0)));
  assert(orgos_midi_get_auto_status().call.status==SYSCALL_EACCES);
  contexts[0].workload=EL0_WORKLOAD_APPLICATION;
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  assert(orgos_midi_get_auto_detail().last_generation==7);
  expect_denied();reset_grants();
  assert(system_irq_authority_grant(test_reference(0)) &&
      system_audit_authority_grant(test_reference(0)));
  expect_denied();reset_grants();
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(0)));
  assert(orgos_usb_set_auto_enabled(false)==SYSCALL_OK && !usb_auto.enabled);
  assert(orgos_midi_set_auto_enabled(false).call.status==SYSCALL_EACCES);
  assert(orgos_system_set_msi_mode(false).call.status==SYSCALL_EACCES);reset_grants();
  assert(application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)));
  assert(orgos_midi_set_auto_enabled(false).result==OBS_PRESENT);
  assert(orgos_midi_get_auto_detail().call.status==SYSCALL_EACCES);
  assert(!midi_auto.enabled && midi_auto.started==1 && midi_auto.output_started==1 &&
      midi_auto.input_pending==1);
  assert(orgos_system_set_msi_mode(false).call.status==SYSCALL_EACCES);
  assert(orgos_usb_set_auto_enabled(false)==SYSCALL_EACCES);
  sender=1;expect_denied();sender=0;reset_grants();
  assert(system_msi_authority_grant(test_reference(0)));
  assert(orgos_system_set_msi_mode(true).info.outcome==IPC_SYSTEM_MSI_ENABLED);
  assert(orgos_system_set_msi_mode(true).info.outcome==IPC_SYSTEM_MSI_REJECTED);
  assert(orgos_system_set_msi_mode(false).info.outcome==IPC_SYSTEM_MSI_DISABLED_VERIFIED);
  assert(orgos_system_set_msi_mode(false).info.outcome==IPC_SYSTEM_MSI_ALREADY_DISABLED);
  assert(orgos_midi_set_auto_enabled(true).call.status==SYSCALL_EACCES);
  assert(orgos_usb_set_auto_enabled(true)==SYSCALL_EACCES);
  reset_grants();assert(application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)) &&
      system_msi_authority_grant(test_reference(0)));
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
    assert(application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(0)) &&
        system_msi_authority_grant(test_reference(0)));
    assert(orgos_midi_set_auto_enabled(true).result==OBS_PRESENT);
    assert(orgos_system_set_msi_mode(true).info.outcome==IPC_SYSTEM_MSI_ENABLED);
    uint64_t old=contexts[0].instance;
    contexts[0].lifetime=EL0_INSTANCE_TERMINATED;expect_denied();
    application_authority_revoke(APPLICATION_GRANT_MIDI_POLICY,0,old);system_authority_revoke(0,old);
    assert(midi_auto.enabled && mode.enabled); // No rollback on revocation.
    contexts[0].instance++;contexts[0].lifetime=EL0_INSTANCE_LIVE;
    contexts[0].state=EL0_CONTEXT_READY;expect_denied();
    assert(midi_auto.enabled && mode.enabled);
    mode.enabled=false;
  }
  puts("Policy: grants/protocol/outcomes/persistence/EL0 rendering PASS");
}

uint64_t timer_now_us(void) {static uint64_t tick;return ++tick;}
