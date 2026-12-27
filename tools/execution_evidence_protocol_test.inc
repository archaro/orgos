static void evidence_protocol(void) {
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,contexts[0].instance);
  begin(0);
  uint64_t current=contexts[0].instance;
  orgos_system_evidence_t q={.kind=IPC_EVIDENCE_FAULT,.index=0,.instance=current};
  assert(orgos_system_get_evidence(q).call.status==SYSCALL_EACCES);
  end();assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));begin(0);
  orgos_system_evidence_result_t r=orgos_system_get_evidence(q);
  assert(!r.call.status && !r.call.bad_reply && !r.result &&
      r.info.instance==current && r.info.entry==12);
  assert(r.info.words[EVIDENCE_OWNER]==EXECUTION_OWNER_PROCESS &&
      r.info.words[EVIDENCE_FLAGS]&EVIDENCE_EXPECTED &&
      !(r.info.words[EVIDENCE_FLAGS]&EVIDENCE_INSPECTED) &&
      r.info.words[EVIDENCE_EXPECTED_PA]==0); // Available PA zero is valid.
  orgos_system_evidence_t binding=r.info;
  for (uint64_t page=1;page<IPC_EVIDENCE_PAGES;page++) {
    q=binding;q.page=page;
    r=orgos_system_get_evidence(q);
    assert(!r.call.status && !r.call.bad_reply && !r.result &&
        r.info.entry==12 && r.info.instance==current && r.info.page==page);
    if (page==1) assert(r.info.words[EVIDENCE_ORIGINAL_FRAME-25]==
        0xdeadbeefcafebabeULL);
  }
  q=binding;q.entry++;q.page=1;
  assert(orgos_system_get_evidence(q).result==IPC_SYSTEM_STALE);
  q=binding;q.instance++;
  assert(orgos_system_get_evidence(q).result==IPC_SYSTEM_STALE);
  q=binding;q.page=1;q.entry=0;
  assert(orgos_system_get_evidence(q).call.status==SYSCALL_EINVAL);
  q=(orgos_system_evidence_t){.kind=IPC_EVIDENCE_IRQ,.index=1};
  r=orgos_system_get_evidence(q);
  assert(!r.call.status && !r.call.bad_reply && !r.result &&
      r.info.token==irq_token && r.info.instance==5 && r.info.entry==12);
  q.index=2;assert(orgos_system_get_evidence(q).call.status==SYSCALL_EINVAL);
  q.index=1;
  binding=r.info;binding.page=1;
  irq_token++;
  assert(orgos_system_get_evidence(binding).result==IPC_SYSTEM_STALE);
  binding.token=irq_token;
  assert(!orgos_system_get_evidence(binding).result);
  irq_present=false;
  assert(orgos_system_get_evidence(q).result==IPC_SYSTEM_ABSENT);
  irq_present=true;
  binding=q;binding.page=1;
  assert(orgos_system_get_evidence(binding).call.status==SYSCALL_EINVAL);
  binding=q;binding.page=IPC_EVIDENCE_PAGES;
  assert(orgos_system_get_evidence(binding).call.status==SYSCALL_EINVAL);
  forced_length=255;
  assert(orgos_system_get_evidence(q).call.bad_reply);forced_length=0;
  corrupt=40;corruption=0xff;q.token=irq_token;
  assert(orgos_system_get_evidence(q).call.bad_reply);corrupt=-1;
  unsigned char request[48]={0},reply[257];
  put64(request,IPC_EVIDENCE_IRQ);put64(request+8,1);
  memset(reply,0xa5,sizeof(reply));
  ipc_result_t result=ipc_system(0,IPC_SYSTEM_EVIDENCE,request,48,reply,256);
  assert(!result.status && result.length==256 && reply[256]==0xa5);
  transfer(IPC_SYSTEM_EVIDENCE,request,48,255,SYSCALL_ENOBUFS);
  transfer(IPC_SYSTEM_EVIDENCE,request,47,256,SYSCALL_EINVAL);
  end();
  puts("Execution evidence protocol: exact multipart binding, zero/absent, authority and bounds PASS");
}
