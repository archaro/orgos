#include "development.h"
#include "development_procedures.h"
#include "console_session.h"
#include "console_output.h"
#include "terminal.h"
#include "string.h"

// Fixed boot experiment: two ordinary peers, interactive supervised console.
// No controls or process-management surface are installed in the application.
static process_ref_t peers[2];
static bool valid=true, captured, finished, interleaved;
static unsigned int recoveries;
static uint64_t entries[2];
static uint64_t previous;
static exception_frame_t frames[2];
static el0_context_info_t records[2];
static unsigned char data[2][EL0_APP_DATA_BYTES], stacks[2][EL0_STACK_BYTES];

void development_console_peers_prepare(void) {
  const application_t *application=application_catalogue_lookup(APPLICATION_DIAGNOSTIC);
  if (PROCESS_CAPACITY<3 || !application) valid=false;
  for (unsigned int n=0;n<2 && valid;n++) {
    unsigned int slot=n ? PROCESS_CAPACITY-1 : 0;
    valid=el0_context_create_application(slot,application,&peers[n])==PROCESS_OK;
    if (valid) valid=el0_context_launch(peers[n])==PROCESS_OK;
  }
  console_printf("Console peers: %s; peer slots 0/%u; console selects an empty slot.\n",
      valid ? "admitted" : "REFUSED",PROCESS_CAPACITY-1);
}
// Observation only. The normal foreground scheduler selects every entry.
void development_console_peers_step(void) {
  if (finished) return;
  if (!captured && valid) {
    bool live=true, done=true;
    for (unsigned int n=0;n<2 && valid;n++) {
      el0_context_info_t info;
      valid=el0_context_get_info(peers[n].slot,&info) &&
          info.instance==peers[n].instance && info.resumptions>=entries[n] &&
          info.resumptions-entries[n]<=1;
      if (!valid) break;
      entries[n]=info.resumptions;
      live &= info.lifetime==EL0_INSTANCE_LIVE && info.resumptions>0;
      done &= info.lifetime==EL0_INSTANCE_TERMINATED;
    }
    console_supervisor_status_t current; console_session_status(&current);
    el0_context_info_t console;
    if (valid && live && current.instance &&
        el0_context_get_info(current.context,&console) &&
        console.instance==current.instance && console.resumptions)
      interleaved=true;
    if (valid && done) {
      valid=interleaved;
      for (unsigned int n=0;n<2 && valid;n++) {
        const user_space_t *space=el0_context_space(peers[n]);
        valid=space && el0_context_get_frame(peers[n].slot,&frames[n]) &&
            el0_context_get_info(peers[n].slot,&records[n]) &&
            records[n].completion_reason==EL0_COMPLETION_APPLICATION_EXIT &&
            !records[n].exit_status;
        if (valid) {
          memcpy(data[n],space->writable.alias,sizeof(data[n]));
          memcpy(stacks[n],space->stack.alias,sizeof(stacks[n]));
        }
      }
      captured=valid;
    }
  }
  // Never interleave trusted output with application UART ownership.
  if (terminal_get_info().state!=TERMINAL_KERNEL) return;
  console_supervisor_status_t status;console_session_status(&status);
  if (status.phase==CONSOLE_PHASE_DEGRADED) valid=false;
  console_supervisor_previous_t old;
  if (captured && console_session_previous(&old) && old.instance!=previous) {
    previous=old.instance;
    valid=valid && old.context!=peers[0].slot && old.context!=peers[1].slot;
    for (unsigned int n=0;n<2 && valid;n++) {
      const user_space_t *space=el0_context_space(peers[n]);
      exception_frame_t frame;el0_context_info_t info;
      valid=space && el0_context_get_frame(peers[n].slot,&frame) &&
          el0_context_get_info(peers[n].slot,&info) &&
          !memcmp(&frames[n],&frame,sizeof(frame)) &&
          !memcmp(&records[n],&info,sizeof(info)) &&
          !memcmp(data[n],space->writable.alias,sizeof(data[n])) &&
          !memcmp(stacks[n],space->stack.alias,sizeof(stacks[n]));
    }
    recoveries++;
  }
  if (!valid || recoveries==2) {
    console_printf("Console/peer automatic interleaving: %s (peer entries %llu/%llu)\n",
        interleaved ? "PASS" : "FAIL",(unsigned long long)entries[0],
        (unsigned long long)entries[1]);
    console_printf("Console peer recovery/isolation: %s (completions %u)\n",
        valid ? "PASS" : "FAIL",recoveries);
    finished=true;
  }
}
