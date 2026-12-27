// Actual endpoint-6 handlers/client codecs; retained supervisor view modeled.
static const uint64_t old_console=(1ULL<<40)+17;
static bool supervisor_present=true, supervisor_watchdog;
static unsigned int supervisor_reads;
void console_session_status(console_supervisor_status_t *s) {
  supervisor_reads++;
  *s=(console_supervisor_status_t){.automatic=true,.phase=CONSOLE_PHASE_EXECUTE,.context=0,.instance=5,
    .required_grants=255,.assigned_grants=255,.attempts=2,.replacements=1,
    .terminations=1,.previous_instance=supervisor_present ? old_console : 0,
    .previous_outcome=supervisor_present ? CONSOLE_OUTCOME_NONZERO : CONSOLE_OUTCOME_NONE,
    .previous_exit_valid=supervisor_present,.previous_exit_status=supervisor_present ? INT32_MIN : 0,.terminal=TERMINAL_APPLICATION};
}
bool console_session_previous(console_supervisor_previous_t *p) {
  supervisor_reads++;
  *p=(console_supervisor_previous_t){.context=0,.instance=old_console,
    .outcome=supervisor_watchdog ? CONSOLE_OUTCOME_WATCHDOG : CONSOLE_OUTCOME_FAULT,
    .termination=supervisor_watchdog ? EL0_TERMINATION_EXECUTION_TIMEOUT : EL0_TERMINATION_FAULT,
    .reclamation=INSTANCE_RECLAIM_BLOCKED,.required_grants=255,.assigned_grants=255,
    .fault_valid=!supervisor_watchdog,.timeout_valid=supervisor_watchdog};
  return supervisor_present;
}
bool console_session_fault(uint64_t instance,el0_context_fault_t *f) {
  assert(instance==old_console);
  *f=(el0_context_fault_t){.evidence={.owner=EXECUTION_OWNER_PROCESS,.process={0,instance},.entry=1},.far_valid=true,
    .frame={.vector=8,.elr=0x800010000,.sp_el0=0x800000ff0,
      .esr=0xf2000000,.spsr=0x60000000,.far=0xdeadbeef}};
  return !supervisor_watchdog;
}
bool console_session_timeout(uint64_t instance,el0_context_timeout_t *t) {
  assert(instance==old_console);
  *t=(el0_context_timeout_t){.evidence={.owner=EXECUTION_OWNER_PROCESS,
      .process={0,instance},.entry=1},.interrupted={.vector=9,.elr=0x90000,
      .sp_el0=EL0_STACK_TOP,.spsr=0x60000000},
    .execution={.instance=instance,.entry=1,.started=100,.deadline=110,.irq_at=111},
    .continued_at=112};
  return supervisor_watchdog;
}
static void supervisor_protocol(void) {
  assert(claim<0);
  system_authority_revoke(0,contexts[0].instance);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,contexts[0].instance);
  begin(0);
  orgos_system_supervisor_result_t s=orgos_system_get_supervisor();
  assert(!s.call.status && !s.call.bad_reply && s.info.previous_exit_status==INT32_MIN &&
      s.info.phase==3 && s.info.instance==5 && s.info.required_grants==255 &&
      s.info.attempts==2 && s.info.terminations==1 && s.info.terminal==2);
  for (int delta=-1;delta<=1;delta+=2) {
    forced_length=IPC_SYSTEM_SUPERVISOR_SIZE+delta;
    assert(orgos_system_get_supervisor().call.bad_reply);
  }
  forced_length=0;
  orgos_system_supervisor_previous_result_t p=
      orgos_system_get_supervisor_previous(old_console);
  assert(!p.call.status && !p.call.bad_reply && p.info.instance==old_console);
  assert(orgos_system_get_supervisor_fault(old_console).call.status==SYSCALL_EACCES);
  assert(orgos_system_get_supervisor_timeout(old_console).call.status==SYSCALL_EACCES);
  assert(orgos_system_get_supervisor_previous(old_console+1).result==IPC_SYSTEM_STALE);
  end();assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));begin(0);
  unsigned char request[8],reply[256];put64(request,old_console);
  const size_t sizes[]={208,160,88,96};
  for (uint64_t op=39;op<=42;op++) {
    size_t n=op==39 ? 0 : 8;
    unsigned int before=supervisor_reads;
    transfer(op,request,n+1,sizes[op-39],SYSCALL_EINVAL);
    transfer(op,request,n,sizes[op-39]-1,SYSCALL_ENOBUFS);
    assert(supervisor_reads==before);
    memset(reply,0xa5,sizeof(reply));
    ipc_result_t r=ipc_system(0,op,request,n,reply,sizeof(reply));
    assert(r.status==0 && r.length==sizes[op-39]);
    for (size_t j=r.length;j<sizeof(reply);j++) assert(reply[j]==0xa5);
  }
  assert(orgos_system_get_supervisor_fault(old_console).info.esr==0xf2000000);
  assert(orgos_system_get_supervisor_timeout(old_console).result==IPC_SYSTEM_ABSENT);
  supervisor_watchdog=true;
  assert(orgos_system_get_supervisor_timeout(old_console).info.irq_at==111);
  assert(orgos_system_get_supervisor_fault(old_console).result==IPC_SYSTEM_ABSENT);
  corrupt=16;corruption=7;
  assert(orgos_system_get_supervisor().call.bad_reply);corrupt=-1;
  corrupt=24;corruption=10;
  assert(orgos_system_get_supervisor_previous(old_console).call.bad_reply);corrupt=-1;
  corrupt=4;corruption=1;
  assert(orgos_system_get_supervisor_timeout(old_console).call.bad_reply);corrupt=-1;
  forced_length=87;
  assert(orgos_system_get_supervisor_timeout(old_console).call.bad_reply);forced_length=0;
  supervisor_present=false;
  assert(orgos_system_get_supervisor_previous(0).result==IPC_SYSTEM_ABSENT);
  memset(reply,0xa5,sizeof(reply));
  ipc_result_t absent=ipc_system(0,40,request,8,reply,sizeof(reply));
  assert(absent.status==0 && absent.length==160);
  for(size_t j=8;j<160;j++) assert(!reply[j]);
  supervisor_present=true;
  transfer(48,NULL,0,256,SYSCALL_ENOSYS);
  transfer(39+(1ULL<<32),NULL,0,256,SYSCALL_ENOSYS);
  // Presentation must distinguish proven absence from inability to query.
  command(console_system_supervisor, "previous",sizeof(rendered)-1);
  assert(strstr(rendered,"Previous console") && !strstr(rendered,"No previous"));
  supervisor_present=false;
  command(console_system_supervisor, "previous",sizeof(rendered)-1);
  assert(strstr(rendered,"No previous supervisor outcome"));
  supervisor_present=true;force_transport=true;
  transport=(orgos_ipc_result_t){SYSCALL_EFAULT,0};
  command(console_system_supervisor, "previous",sizeof(rendered)-1);
  assert(strstr(rendered,"service/transport failure") && !strstr(rendered,"No previous"));
  force_transport=false;corrupt=16;corruption=7;
  command(console_system_supervisor, "previous",sizeof(rendered)-1);
  assert(strstr(rendered,"malformed service reply") && !strstr(rendered,"No previous"));
  corrupt=-1;
  command(console_system_supervisor, "previous",0);assert(failed);
  end();application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,contexts[0].instance);
  puts("Supervisor observation: full-width identity, grants, wire/codec bounds and retained evidence PASS");
}
