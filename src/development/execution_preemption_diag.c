#include "execution_preemption_diag.h"
#include "development.h"
#include "console_session.h"
#include "console_output.h"
#include "el0_arch_diag.h"
#include "foreground_timing.h"
#include "timer.h"
#include "string.h"

static process_ref_t peers[2];
static uint64_t seeds[2], progress[2], entries[2], ticks[2], previous, last_check;
static bool valid=true, finished, console_ran;
static unsigned int recoveries;
extern const char execution_preemption_compute[], execution_preemption_compute_end[];

void development_preemption_prepare(void) {
  const application_t *app=application_catalogue_lookup(APPLICATION_DIAGNOSTIC);
  valid=PROCESS_CAPACITY>=3 && app;
  for (unsigned int n=0;n<2 && valid;n++) {
    unsigned int slot=n ? PROCESS_CAPACITY-1 : 0;
    valid=el0_context_create_preemption_fixture(slot,app,&peers[n])==PROCESS_OK;
    if (!valid) break;
    seeds[n]=UINT64_C(0xbeef000000000000) ^ (peers[n].instance<<16) ^ slot;
    const user_space_t *space=el0_context_space(peers[n]);
    valid=space!=NULL;
    if (valid) {
      memset(space->writable.alias,0,PREEMPT_CONTROL_BYTES);
      memcpy(space->writable.alias+PREEMPT_SEED,&seeds[n],sizeof(seeds[n]));
      valid=el0_context_launch(peers[n])==PROCESS_OK;
    }
  }
  foreground_timing_start();
  console_printf("Preemption peers: %s; slots 0/%u; no computation syscalls.\n",
      valid ? "launched" : "REFUSED",PROCESS_CAPACITY-1);
  console_puts("Use process status, irq and normal console/MIDI commands; restart twice after at least two seconds each.\n");
}
void development_preemption_step(void) {
  if (finished) return;
  uint64_t now=timer_now_us();
  if (valid && now-last_check>=100000) {
    last_check=now;
    for (unsigned int n=0;n<2 && valid;n++) {
      el0_context_info_t i; exception_frame_t frame;
      const user_space_t *space=el0_context_space(peers[n]);
      uint64_t started=0, pair[2]={0}, tp=0;
      valid=space && el0_context_get_info(peers[n].slot,&i) &&
          i.instance==peers[n].instance && i.lifetime==EL0_INSTANCE_LIVE &&
          (i.state==EL0_CONTEXT_READY || i.state==EL0_CONTEXT_YIELDED) &&
          i.execution.policy==EXECUTION_ORDINARY && !i.execution.timeouts &&
          !i.kernel_failures && i.execution.preemptions>=entries[n];
      if (!valid) break;
      if (i.execution.preemptions==entries[n]) continue;
      memcpy(&started,space->writable.alias+PREEMPT_STARTED,sizeof(started));
      if (!started) continue; // Initial entry can be delayed by ordinary EL1 work.
      memcpy(pair,space->writable.alias+PREEMPT_PROGRESS,sizeof(pair));
      valid=started==1 && pair[0]>progress[n] &&
          pair[1]==seeds[n]+pair[0]*UINT64_C(0x100000001) && i.execution.ticks>ticks[n] &&
          el0_context_get_frame(peers[n].slot,&frame) && frame.vector==9 &&
          frame.elr>=(uintptr_t)execution_preemption_compute &&
          frame.elr<(uintptr_t)execution_preemption_compute_end &&
          frame.sp_el0==EL0_STACK_TOP-64 && frame.sp==frame.sp_el0 &&
          !(frame.spsr&0x1f) && el0_context_arch_tp(peers[n],&tp) &&
          tp==seeds[n] && el0_arch_kernel_tp_zero();
      entries[n]=i.execution.preemptions; ticks[n]=i.execution.ticks; progress[n]=pair[0];
    }
    console_supervisor_status_t s; console_session_status(&s);
    el0_context_info_t c;
    console_ran |= s.instance && el0_context_get_info(s.context,&c) &&
        c.instance==s.instance && c.resumptions>1;
  }
  if (terminal_get_info().state!=TERMINAL_KERNEL) return;
  console_supervisor_status_t s; console_session_status(&s);
  if (s.phase==CONSOLE_PHASE_DEGRADED) valid=false;
  console_supervisor_previous_t old;
  if (console_session_previous(&old) && old.instance!=previous) {
    previous=old.instance; recoveries++;
    valid=valid && old.context!=peers[0].slot && old.context!=peers[1].slot;
  }
  if (valid && recoveries<2) return;
  execution_watchdog_info_t w; execution_watchdog_read(&w);
  valid=valid && console_ran && entries[0]>10 && entries[1]>10 &&
      ticks[0]>w.budget_ticks && ticks[1]>w.budget_ticks;
  foreground_timing_stop();
  foreground_timing_info_t timing; foreground_timing_read(&timing);
  console_printf("Resumable compute/context/recovery: %s; console recoveries %u\n",
      valid ? "PASS" : "FAIL",recoveries);
  for (unsigned int n=0;n<2;n++)
    console_printf("  peer %u instance %llu: progress %llu preemptions %llu execution ticks %llu\n",
        peers[n].slot,(unsigned long long)peers[n].instance,(unsigned long long)progress[n],
        (unsigned long long)entries[n],(unsigned long long)ticks[n]);
  foreground_timing_row_t row=timing.rows[FOREGROUND_SCHEDULE];
  console_printf("  scheduling calls/total/max us: %llu/%llu/%llu; max preemption stop-to-return ticks %llu (Hz %llu)\n",
      (unsigned long long)row.calls,(unsigned long long)row.total_us,(unsigned long long)row.max_us,
      (unsigned long long)w.max_preemption_return_ticks,(unsigned long long)w.frequency);
  const foreground_timing_stage_t stages[]={FOREGROUND_MMU,FOREGROUND_ROOT,FOREGROUND_PROBE};
  const char *const names[]={"MMU audits","root selection","stack/peer probes"};
  for (unsigned int n=0;n<3;n++) {
    row=timing.rows[stages[n]];
    console_printf("  %s calls/total/max us: %llu/%llu/%llu\n",names[n],
        (unsigned long long)row.calls,(unsigned long long)row.total_us,(unsigned long long)row.max_us);
  }
  finished=true; // Peers keep computing under the ordinary scheduler.
}
