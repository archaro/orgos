static void structured_protocol(void) {
  unsigned int high=PROCESS_CAPACITY-1;
  el0_context_info_t saved=contexts[high];
  uint64_t caller=contexts[0].instance;
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,caller);
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  begin(0);
  orgos_system_catalogue_result_t catalogue=orgos_system_get_catalogue();
  assert(!catalogue.call.status && catalogue.count==1 && catalogue.capacity==2 && !catalogue.boot_selector);
  orgos_system_application_result_t app=orgos_system_get_application(0);
  assert(!app.call.status && !app.call.bad_reply && app.info.selector==APPLICATION_DIAGNOSTIC &&
      !strcmp(app.info.name,"diagnostic") && app.info.text_bytes==5000);
  assert(orgos_system_get_application(1).result==IPC_SYSTEM_END);
  assert(orgos_system_get_application(2).call.status==SYSCALL_EINVAL);
  const int bad_app[]={4,8,24,32,47,208,239};
  for (unsigned int n=0;n<sizeof(bad_app)/sizeof(bad_app[0]);n++) {
    corrupt=bad_app[n];corruption=0xff;
    assert(orgos_system_get_application(0).call.bad_reply);corrupt=-1;
  }
  forced_length=239;assert(orgos_system_get_application(0).call.bad_reply);forced_length=0;
  corrupt=8;corruption=1;assert(orgos_system_get_application(1).call.bad_reply);corrupt=-1;
  multi_catalogue=true;
  assert(orgos_system_get_catalogue().count==2);
  app=orgos_system_get_application(1);
  assert(!app.call.status && !app.call.bad_reply && !strcmp(app.info.name,"console"));
  assert(orgos_system_get_application(2).result==IPC_SYSTEM_END);
  command(console_system_application,"list",sizeof(rendered)-1);
  assert(strstr(rendered,"Application console") && strstr(rendered,"Application diagnostic"));
  command(console_system_application,"status console",sizeof(rendered)-1);
  assert(strstr(rendered,"payload_bytes") && strstr(rendered,"image:"));
  historical_unavailable=true;
  assert(orgos_system_get_process_fault(0,caller).result==IPC_SYSTEM_UNAVAILABLE);
  assert(orgos_system_get_process_timeout(0,caller).result==IPC_SYSTEM_UNAVAILABLE);
  assert(orgos_system_get_evidence((orgos_system_evidence_t){
      .kind=IPC_EVIDENCE_FAULT,.index=0,.instance=caller}).result==IPC_SYSTEM_UNAVAILABLE);
  historical_unavailable=false;
  unsigned char request[16]={0},reply[256];
  const struct {uint64_t op;size_t n,size;} shapes[]={
    {IPC_SYSTEM_PROCESS_TABLE,0,IPC_SYSTEM_PROCESS_TABLE_SIZE},
    {IPC_SYSTEM_PROCESS_SLOT,8,IPC_SYSTEM_PROCESS_SLOT_SIZE},
    {IPC_SYSTEM_CATALOGUE,0,IPC_SYSTEM_CATALOGUE_SIZE},
    {IPC_SYSTEM_APPLICATION,8,IPC_SYSTEM_APPLICATION_SIZE}};
  for (unsigned int n=0;n<4;n++) {
    transfer(shapes[n].op,request,shapes[n].n+1,256,SYSCALL_EINVAL);
    transfer(shapes[n].op,request,shapes[n].n,shapes[n].size-1,SYSCALL_ENOBUFS);
    if (shapes[n].n) {
      request[4]=1;transfer(shapes[n].op,request,shapes[n].n,256,SYSCALL_EINVAL);request[4]=0;
    }
  }
  contexts[high]=(el0_context_info_t){0};
  assert(orgos_system_get_process_slot(high).result==IPC_SYSTEM_ABSENT);
  assert(orgos_system_get_process_slot(PROCESS_CAPACITY).result==IPC_SYSTEM_END);
  assert(orgos_system_get_process_slot(PROCESS_CAPACITY+1).call.status==SYSCALL_EINVAL);
  assert(orgos_system_get_process(high,0).call.status==SYSCALL_EINVAL);
  contexts[high]=(el0_context_info_t){.state=EL0_CONTEXT_QUARANTINED,
    .space_allocated=true,.space_corrupt=true};
  orgos_system_process_slot_result_t quarantine=orgos_system_get_process_slot(high);
  assert(!quarantine.call.bad_reply && !quarantine.instance && quarantine.state==8);
  char quarantined_args[32];snprintf(quarantined_args,sizeof(quarantined_args),"status %u",high);
  command(console_system_process,quarantined_args,sizeof(rendered)-1);
  assert(strstr(rendered,"QUARANTINED") && strstr(rendered,"no admitted instance"));
  contexts[high]=(el0_context_info_t){.state=EL0_CONTEXT_READY,.instance=9001,
    .workload=EL0_WORKLOAD_APPLICATION,.lifetime=EL0_INSTANCE_LIVE,.space_allocated=true};
  console_image_slot=(int)high;
  orgos_system_process_slot_result_t found=orgos_system_get_process_slot(high);
  assert(!found.call.bad_reply && found.instance==9001 && found.slot==high);
  orgos_system_process_result_t process=orgos_system_get_process(high,found.instance);
  assert(!process.call.bad_reply && process.info.association_available &&
      process.info.application_selector==APPLICATION_CONSOLE &&
      !memcmp(process.info.image,fixture_console.image.identity.bytes,32));
  orgos_system_process_table_result_t table=orgos_system_get_process_table();
  assert(!table.call.bad_reply && table.capacity==PROCESS_CAPACITY && table.occupied==3 &&
      table.available==PROCESS_CAPACITY-3);
  corrupt=16;corruption=0xff;assert(orgos_system_get_process_table().call.bad_reply);corrupt=-1;
  corrupt=8;corruption=0xff;assert(orgos_system_get_process_slot(high).call.bad_reply);corrupt=-1;
  const int bad_process[]={4,8,16,24,32,40,48,56,64,79,96,104,112,120,128,136};
  for (unsigned int n=0;n<sizeof(bad_process)/sizeof(bad_process[0]);n++) {
    corrupt=bad_process[n];corruption=0xff;
    assert(orgos_system_get_process(high,9001).call.bad_reply);corrupt=-1;
  }
  contexts[high]=(el0_context_info_t){0};
  assert(orgos_system_get_process(high,found.instance).result==IPC_SYSTEM_STALE);
  contexts[high]=(el0_context_info_t){
    .state=EL0_CONTEXT_QUARANTINED,.instance=9002,.workload=EL0_WORKLOAD_APPLICATION,
    .lifetime=EL0_INSTANCE_TERMINATED,.space_allocated=true,.space_corrupt=true,
    .reclamation=INSTANCE_RECLAIM_BLOCKED};
  process=orgos_system_get_process(high,9002);
  assert(!process.call.bad_reply && !process.info.association_available && process.info.space_corrupt &&
      process.info.state==IPC_SYSTEM_PROCESS_QUARANTINED && process.info.reclamation==IPC_SYSTEM_RECLAIM_BLOCKED);
  assert(orgos_system_get_process_mapping(high,9002).result==IPC_SYSTEM_UNAVAILABLE);
  char args[48];snprintf(args,sizeof(args),"status %u",high);
  command(console_system_process,args,sizeof(rendered)-1);
  assert(strstr(rendered,"QUARANTINED") && strstr(rendered,"ownership: unavailable"));
  contexts[high].space_corrupt=false;contexts[high].state=EL0_CONTEXT_EXITED;
  contexts[high].reclamation=INSTANCE_RECLAIM_PENDING;
  assert(orgos_system_get_process(high,9002).info.reclamation==IPC_SYSTEM_RECLAIM_PENDING);
  replace_slot=high;replace_on_operation=IPC_SYSTEM_PROCESS_MAPPING;
  command(console_system_process,args,sizeof(rendered)-1);
  assert(strstr(rendered,"instance changed; inspect again") && !strstr(rendered,"Process fault"));
  replace_on_operation=IPC_SYSTEM_PROCESS;
  command(console_system_process,args,sizeof(rendered)-1);
  assert(strstr(rendered,"instance changed; inspect again") && !strstr(rendered,"Process mapping"));
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,caller);
  assert(orgos_system_get_process_mapping(high,contexts[high].instance).call.status==SYSCALL_EACCES);
  assert(!orgos_system_get_process(high,contexts[high].instance).call.status);
  put32(request,high);put64(request+8,1);
  ipc_result_t stale=ipc_system(0,IPC_SYSTEM_PROCESS,request,16,reply,256);
  assert(!stale.status && u64(reply)==IPC_SYSTEM_STALE);
  for (unsigned int n=8;n<stale.length;n++) assert(!reply[n]);
  end();contexts[high]=saved;console_image_slot=-1;multi_catalogue=false;
  puts("Structured observation: catalogue/process/codecs/exact multi-call races/authority/presentation PASS");
}
