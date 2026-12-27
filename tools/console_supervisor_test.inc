#include "process_reference_test.h"
// Real supervisor + context/lifetime/grants/terminal; CPU/UART edges modeled.
#include <stdarg.h>
#include "console_session.h"
static bool reject_admission, reject_reset;
static unsigned int degraded_notices, raw_reads;
bool uart_try_getc(uint8_t *c) { raw_reads++; *c='h'; return true; }
static process_result_t supervisor_admit(unsigned int slot,
    const application_t *application,
    process_ref_t *created) {
  return reject_admission ? PROCESS_UNAVAILABLE :
      el0_context_create_application(slot,application,created);
}
process_result_t development_console_create(unsigned int slot,
    const application_t *application,
    process_ref_t *created) {
  return supervisor_admit(slot,application,created);
}
static process_result_t supervisor_destroy(process_ref_t reference) {
  return reject_reset ? PROCESS_REJECTED : el0_context_destroy(reference);
}
void console_puts(const char *s) {(void)s;}
void console_putc(char c) {(void)c;}
static bool process_format(const char *text,const char *prefix) {
  while (*prefix) if (*text++!=*prefix++) return false;
  return true;
}
void console_printf(const char *format, ...) {
  if (fixed_multiprocess_script && process_format(format,"Console peer recovery/isolation:")) {
    va_list args;va_start(args,format);
    assert(!memcmp(va_arg(args,const char *),"PASS",5) && va_arg(args,unsigned int)==2);
    va_end(args);console_peer_passes++;return;
  }
  if (fixed_multiprocess_script && process_format(format,"Explicit multiprocess")) {
    va_list arguments;va_start(arguments,format);
    assert(!memcmp(va_arg(arguments,const char *),"PASS",5));multiprocess_passes++;
    va_end(arguments);return;
  }
  if (!fixed_process_script) return;
  va_list args;va_start(args,format);
  if (process_format(format,"Process execution/destruction/reuse round")) {
    assert(va_arg(args,unsigned int)==process_rounds++);
    assert(!memcmp(va_arg(args,const char *),"PASS",5));
  } else if (process_format(format,"Generalized processes:")) {
    assert(!memcmp(va_arg(args,const char *),"PASS",5));process_passes++;
  }
  va_end(args);
}
static bool notice_blocked;
bool uart_try_putc(uint8_t c) {
  if (notice_blocked) return false;
  if (c == '\n') degraded_notices++;
  return true;
}
#define el0_context_destroy supervisor_destroy
#include "../src/console_session.c"
#undef el0_context_destroy

static void supervisor_tick(void) {
  el0_context_reclaim_step();
  console_session_step();
  if (session.phase==CONSOLE_PHASE_DEGRADED || session.phase==CONSOLE_PHASE_IDLE) {
    unsigned char reply[32];memset(reply,0xa5,sizeof(reply));
    unsigned int before=raw_reads;
    for (unsigned int id=0;id<2;id++) {
      ipc_result_t r=ipc_console(id,IPC_CONSOLE_READ,NULL,0,reply,sizeof(reply));
      assert(r.status==SYSCALL_EACCES && !r.length);
    }
    assert(raw_reads==before);
    for (unsigned int n=0;n<sizeof(reply);n++) assert(reply[n]==0xa5);
  }
}
static void supervisor_fresh(void) {
  rx_empty=true;masked=false;midi_close_blocked=false;
  reject_admission=reject_reset=false;
  trap=CALL;application_status=0;
  for (unsigned int id=0;id<2;id++) {
    el0_context_info_t old=info(id);
    if (old.instance && old.lifetime==EL0_INSTANCE_LIVE)
      assert(el0_context_terminate((process_ref_t){id, old.instance}));
  }
  for (unsigned int n=0;n<8;n++) el0_context_reclaim_step();
  assert(native_retire(test_reference(0)) &&
      native_retire(test_reference(1)));
  session=(__typeof__(session)){0};degraded_notices=0;notice_blocked=false;
  counter+=100000;
}
static void supervisor_running(void) {
  console_session_boot(true);
  supervisor_tick();
  assert(info(0).state==EL0_CONTEXT_READY && !info(0).resumptions);
  supervisor_tick();
  assert(info(0).state==EL0_CONTEXT_YIELDED && session.phase==CONSOLE_PHASE_EXECUTE);
  assert(session.assigned==255 && session.required==255);
}
static void supervisor_replacement(uint64_t old) {
  if (session.phase==CONSOLE_PHASE_RECLAIM) supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_PACE && info(0).state==EL0_CONTEXT_EMPTY);
  if (counter<session.next_start) {
    counter=session.next_start-1;supervisor_tick();
    assert(info(0).state==EL0_CONTEXT_EMPTY);
    counter++;
  }
  supervisor_tick(); // Select admission, not an entry.
  assert(session.phase==CONSOLE_PHASE_START);
  trap=CALL;supervisor_tick();supervisor_tick();
  assert(info(0).instance>old && session.assigned==255);
}
static bool supervisor_grant(unsigned int bit,unsigned int id) {
  switch (bit) {
    case 1:return application_authority_grant(APPLICATION_GRANT_USB_POLICY,test_reference(id));
    case 2:return application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(id));
    case 4:return system_irq_authority_grant(test_reference(id));
    case 8:return system_audit_authority_grant(test_reference(id));
    case 16:return application_authority_grant(APPLICATION_GRANT_MIDI_POLICY,test_reference(id));
    case 32:return system_msi_authority_grant(test_reference(id));
    case 64:return usb_hardware_authority_grant(test_reference(id));
    case 128:return application_authority_grant(APPLICATION_GRANT_MIDI_PROVISION,test_reference(id));
  }
  abort();
}
static void supervisor_tests(void) {
  for (unsigned int mode=0;mode<6;mode++) {
    supervisor_fresh();supervisor_running();
    uint64_t old=info(0).instance;
    memset(el0_context_slot_space(0)->writable.alias,0x51,EL0_APP_DATA_BYTES);
    counter+=2000000;
    trap=mode==4 ? FAULT : mode==5 ? WATCHDOG : EXIT;
    application_status=mode==1 ? CONSOLE_EXIT_RESTART : mode==2 ? -7 :
        mode==3 ? INT32_MIN : 0;
    supervisor_tick();
    assert(info(0).lifetime==EL0_INSTANCE_TERMINATED);
    console_supervisor_previous_t previous;
    assert(console_session_previous(&previous) && previous.instance==old);
    assert(previous.exit_valid==(mode<4));
    assert(previous.exit_status==(mode<4 ? application_status : 0));
    static el0_context_fault_t original_fault;
    static el0_context_timeout_t original_timeout;
    if (mode==4) {
      el0_context_fault_t f;assert(console_session_fault(old,&f));
      assert(!memcmp(&f.frame,&trapped,sizeof(trapped)));
      assert(f.evidence.process.instance==old && f.evidence.entry &&
          f.evidence.finalized && f.evidence.continuation_valid);
      original_fault=f;
    }
    if (mode==5) {
      el0_context_timeout_t t;assert(console_session_timeout(old,&t));
      assert(t.interrupted.esr==0xbaad && t.execution.instance==old);
      assert(!previous.fault_valid);
      assert(t.evidence.process.instance==old && t.evidence.entry==
          t.execution.entry && t.evidence.finalized &&
          t.evidence.continuation_valid);
      original_timeout=t;
    }
    supervisor_replacement(old);
    if (mode==4) {
      el0_context_fault_t f;assert(console_session_fault(old,&f));
      assert(!memcmp(&f,&original_fault,sizeof(f)));
    }
    if (mode==5) {
      el0_context_timeout_t t;assert(console_session_timeout(old,&t));
      assert(!memcmp(&t,&original_timeout,sizeof(t)));
    }
    assert(console_session_previous(&previous) && previous.instance==old);
    // Actual admission scrubs all BSS/stack bytes and restores template data.
    for (size_t i=0;i<EL0_APP_DATA_BYTES;i++) {
      const application_image_t *image=el0_context_slot_space(0)->image;
      size_t offset=image->data_start-image->writable.start;
      unsigned char wanted=i>=offset && i-offset<image->data_size ?
          ((const unsigned char *)image->data_template)[i-offset] : 0;
      assert(((unsigned char
          *)el0_context_slot_space(0)->writable.alias)[i]==wanted);
    }
    claim(0);
    assert(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0) &&
        application_authority_authorized(APPLICATION_GRANT_OBSERVATION,0) &&
        system_irq_authority_authorized(0) && system_audit_authority_authorized(0) &&
        application_authority_authorized(APPLICATION_GRANT_MIDI_POLICY,0) && system_msi_authority_authorized(0) &&
        usb_hardware_authority_authorized(0) && application_authority_authorized(APPLICATION_GRANT_MIDI_PROVISION,0));
    assert(el0_context_syscall_complete(0,0,0));
    assert((el0_context_create_application(1,test_application(), NULL) == PROCESS_OK));
    claim(1);assert(!application_authority_authorized(APPLICATION_GRANT_USB_POLICY,1) &&
        !system_irq_authority_authorized(1) && !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,1));
    assert(el0_context_syscall_complete(1,0,0));
  }
  // Required grants deny a partial console without disturbing a peer owner.
  for (unsigned int bit=1;bit<=128;bit<<=1) {
    supervisor_fresh();assert((el0_context_create_application(1,test_application(),
        NULL) == PROCESS_OK));
    assert(supervisor_grant(bit,1));
    uint64_t peer=info(1).instance;
    console_session_boot(true);supervisor_tick();
    assert(session.phase==CONSOLE_PHASE_DEGRADED && session.notice_size>0);
    assert(session.degraded==CONSOLE_DEGRADED_REQUIRED_GRANT);
    assert(!info(0).resumptions && info(0).lifetime==EL0_INSTANCE_TERMINATED);
    assert(info(1).instance==peer && info(1).lifetime==EL0_INSTANCE_LIVE);
    for (unsigned int n=0;n<10;n++) supervisor_tick();
    assert(session.attempts==1 && session.notice_size>0);
    unsigned int sent=session.notice_sent;
    notice_blocked=true;supervisor_tick();assert(session.notice_sent==sent);
    notice_blocked=false;
    for (unsigned int n=0;n<32;n++) supervisor_tick();
    assert(session.notice_sent==session.notice_size && degraded_notices==1);
  }
  // A failed replacement must not overwrite the executed instance's fault.
  supervisor_fresh();supervisor_running();counter+=2000000;
  trap=FAULT;uint64_t retained=info(0).instance;supervisor_tick();
  supervisor_tick();assert(session.phase==CONSOLE_PHASE_PACE);
  assert((el0_context_create_application(1,test_application(), NULL) == PROCESS_OK));
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(1)));
  counter=session.next_start;supervisor_tick();supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED && session.process.instance>retained
      &&
      session.previous.instance==retained && session.previous.fault_valid &&
      session.launch==CONSOLE_SESSION_OBSERVATION_GRANT_FAILED);
  // A delayed supervisor must neither execute nor revoke a new occupant.
  supervisor_fresh();supervisor_running();
  process_ref_t original=session.process, replacement;
  assert(el0_context_terminate(original));
  rx_empty=true;el0_context_reclaim_step();
  assert(native_retire(original));
  assert((el0_context_create_application(0,test_application(), &replacement) == PROCESS_OK));
  assert(application_authority_grant(APPLICATION_GRANT_USB_POLICY,replacement));
  assert(terminal_request_grant(replacement));
  terminal_step();
  el0_context_info_t replacement_before=info(0);
  terminal_info_t terminal_before=terminal_get_info();
  console_session_step();
  el0_context_info_t replacement_after=info(0);
  terminal_info_t terminal_after=terminal_get_info();
  assert(session.phase==CONSOLE_PHASE_DEGRADED && !session.cancel_pending);
  assert(!memcmp(&replacement_before,&replacement_after,sizeof(replacement_before)));
  assert(!memcmp(&terminal_before,&terminal_after,sizeof(terminal_before)));
  assert(el0_context_live(replacement));
  claim(0);assert(application_authority_authorized(APPLICATION_GRANT_USB_POLICY,0));
  assert(el0_context_syscall_complete(0,0,0));
  // Peer service claims prevent startup without counting a failed admission.
  supervisor_fresh();assert((el0_context_create_application(1,test_application(),
      NULL) == PROCESS_OK));claim(1);
  console_session_boot(true);supervisor_tick();
  assert(session.attempts==0 && info(0).state==EL0_CONTEXT_EMPTY);
  assert(el0_context_syscall_complete(1,0,0));supervisor_tick();
  assert(session.attempts==1 && info(0).state==EL0_CONTEXT_READY);
  // A competing claim prevents entry/cancellation; cancellation is retried
  // only after quiescence, with no replacement or interpreter fallback.
  supervisor_fresh();supervisor_running();
  assert((el0_context_create_application(1,test_application(),
      NULL) == PROCESS_OK));claim(1);supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED && session.cancel_pending);
  assert(el0_context_syscall_complete(1,0,0));supervisor_tick();
  assert(info(0).lifetime==EL0_INSTANCE_TERMINATED && !session.cancel_pending);
  supervisor_fresh();reject_admission=true;
  console_session_boot(true);supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED && session.attempts==1 &&
      session.degraded==CONSOLE_DEGRADED_ADMISSION);
  // Continuous startup RX is a blocked handover, never another admission.
  supervisor_fresh();rx_empty=false;console_session_boot(true);
  supervisor_tick();uint64_t old=info(0).instance;
  counter+=CONSOLE_RECOVERY_TIMEOUT_US;supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED && session.attempts==1);
  assert(info(0).instance==old && !info(0).resumptions &&
      info(0).lifetime==EL0_INSTANCE_TERMINATED);
  assert(!(el0_context_destroy(test_reference(0)) == PROCESS_OK));
  rx_empty=true;supervisor_tick();
  assert(info(0).reclamation==INSTANCE_RECLAIM_COMPLETE &&
      session.phase==CONSOLE_PHASE_DEGRADED); // Late cleanup cannot authorize retry.
  // Terminal reclamation blocks all reuse and is independently timeout-bound.
  supervisor_fresh();supervisor_running();old=info(0).instance;
  counter+=2000000;rx_empty=false;trap=EXIT;supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_RECLAIM &&
      !(el0_context_destroy(test_reference(0)) == PROCESS_OK));
  for (unsigned int n=0;n<3;n++) supervisor_tick();
  assert(info(0).instance==old && session.attempts==1);
  counter+=CONSOLE_RECOVERY_TIMEOUT_US;supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED &&
      session.degraded==CONSOLE_DEGRADED_CLEANUP_TIMEOUT);
  // A reset refusal is never replaced by direct admission from EXITED.
  supervisor_fresh();supervisor_running();counter+=2000000;
  trap=EXIT;supervisor_tick();reject_reset=true;supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED && session.attempts==1 &&
      session.degraded==CONSOLE_DEGRADED_DESTROY);
  // Both unexpected failures and ordinary immediate completions are bounded.
  for (unsigned int kind=0;kind<3;kind++) {
    supervisor_fresh();supervisor_running();
    for (unsigned int n=0;n<3;n++) {
      old=info(0).instance;
      trap=kind==0 ? FAULT : EXIT;
      application_status=kind==2 ? CONSOLE_EXIT_RESTART : 0;
      supervisor_tick();
      if (n<2) supervisor_replacement(old);
    }
    assert(session.phase==CONSOLE_PHASE_DEGRADED && session.attempts==3);
    assert(session.degraded==(kind==0 ?
        CONSOLE_DEGRADED_UNEXPECTED_LIMIT :
        CONSOLE_DEGRADED_SHORT_LOOP));
  }
  // Explicit rolling window: the event exactly ten seconds old still counts.
  for (unsigned int outside=0;outside<2;outside++) {
    supervisor_fresh();supervisor_running();
    uint64_t first=counter+2000000;
    for (unsigned int n=0;n<3;n++) {
      counter=first+n*5000000ULL+(n==2 ? outside : 0);
      trap=FAULT;old=info(0).instance;supervisor_tick();
      if (n<2) supervisor_replacement(old);
    }
    assert((session.phase==CONSOLE_PHASE_DEGRADED)==!outside);
  }
#ifndef MIDI_NATIVE_LIFETIME
  // Real trusted resource table with a deliberately busy native close edge.
  supervisor_fresh();supervisor_running();counter+=2000000;
  claim(0);midi_resource_result_t resource;
  assert(midi_resources_open(0,1,42,55,&resource)==IPC_MIDI_OK);
  assert(el0_context_syscall_complete(0,0,0));
  midi_close_blocked=true;trap=EXIT;supervisor_tick();old=info(0).instance;
  assert(session.phase==CONSOLE_PHASE_RECLAIM &&
      !(el0_context_destroy(test_reference(0)) == PROCESS_OK));
  for (unsigned int n=0;n<3;n++) supervisor_tick();
  assert(info(0).instance==old && session.attempts==1);
  midi_close_blocked=false;supervisor_tick();supervisor_replacement(old);
  // A held native owner reaches a deadline without converting BUSY to reuse.
  supervisor_fresh();supervisor_running();counter+=2000000;claim(0);
  assert(midi_resources_open(0,1,42,55,&resource)==IPC_MIDI_OK);
  assert(el0_context_syscall_complete(0,0,0));
  midi_close_blocked=true;trap=EXIT;supervisor_tick();old=info(0).instance;
  counter+=CONSOLE_RECOVERY_TIMEOUT_US;supervisor_tick();
  assert(session.phase==CONSOLE_PHASE_DEGRADED &&
      session.degraded==CONSOLE_DEGRADED_CLEANUP_TIMEOUT &&
      info(0).instance==old && !(el0_context_destroy(test_reference(0)) == PROCESS_OK));
  midi_close_blocked=false;supervisor_tick();supervisor_tick();
  assert(info(0).reclamation==INSTANCE_RECLAIM_COMPLETE &&
      session.phase==CONSOLE_PHASE_DEGRADED && session.attempts==1);
#else
  // Real native SysEx cancellation under queue pressure, no synthetic close.
  supervisor_fresh();supervisor_running();counter+=2000000;
  midi_native_lifetime_prepare();claim(0);
  midi_port_info_t definition;assert(midi_port_get_info(1,&definition)==MIDI_STATUS_OK);
  midi_resource_result_t resource;
  assert(midi_resources_open(0,1,definition.definition_serial,55,&resource)==IPC_MIDI_OK);
  uint64_t sysex,duration;bool denied,valid;size_t accepted;
  midi_public_session_t session_info;unsigned char payload[191]={0};
  assert(midi_sessions_begin(0,resource.id,&sysex,&duration,&denied)==IPC_MIDI_OK);
  assert(midi_sessions_payload(0,sysex,payload,sizeof(payload),&accepted,
      &session_info,&denied,&valid)==IPC_MIDI_OK && accepted==sizeof(payload));
  assert(el0_context_syscall_complete(0,0,0));
  trap=EXIT;supervisor_tick();old=info(0).instance;
  assert(session.phase==CONSOLE_PHASE_RECLAIM &&
      !(el0_context_destroy(test_reference(0)) == PROCESS_OK));
  midi_native_lifetime_progress();supervisor_tick();
  midi_native_lifetime_check();supervisor_replacement(old);
#endif
  supervisor_fresh();console_session_boot(false);supervisor_tick();
  assert(info(0).state==EL0_CONTEXT_EMPTY && session.phase==CONSOLE_PHASE_IDLE);
  puts("Console supervisor: real lifetime/grants/terminal/reuse, policies, retention, pacing and cleanup PASS");
}
