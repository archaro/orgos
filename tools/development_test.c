// Real fixed procedure coordinator with modeled hardware/foreground edges.
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/development/procedures.c"
#include "foreground_timing.h"

static uint64_t clock_us, clock_reads;
static bool claim, foreign_terminal, production_owner, raw_owner, present;
static bool complete, uncertain, retired, retirement_failure, replacement;
static unsigned int starts, reads, arms, quiesces, reaps, policy_changes;
static char log_text[16384]; static size_t log_used;
void console_printf(const char *format, ...) {
  va_list args; va_start(args,format);
  log_used += vsnprintf(log_text+log_used,sizeof(log_text)-log_used,format,args);
  va_end(args); assert(log_used < sizeof(log_text));
}
void console_puts(const char *s) { console_printf("%s",s); }
void console_putc(char c) { console_printf("%c",c); }
uint64_t timer_now_us(void) { clock_reads++; return clock_us; }
bool el0_context_foreground_quiescent(void) { return !claim; }
terminal_info_t terminal_get_info(void) {
  return (terminal_info_t){.state=foreign_terminal ? TERMINAL_APPLICATION : TERMINAL_KERNEL};
}
void midi_auto_set_enabled(bool enabled) { assert(!enabled); policy_changes++; }
static usb_device_t device(void) {
  return (usb_device_t){.root_port=1,.parent_slot=2,.parent_port=3,
    .slot_id=4,.generation=replacement ? 10 : 9,.state=USB_DEVICE_ACTIVE};
}
bool usb_get_device_at(unsigned int i, usb_device_t *d) {
  *d=device(); return present && i==0;
}
bool usb_get_device_by_generation(uint32_t g, usb_device_t *d) {
  *d=device(); return present && g==d->generation;
}
bool usb_get_device_by_slot(uint8_t slot, usb_device_t *d) {
  *d=device(); return present && slot==4;
}
bool usb_get_device_by_connection(uint8_t root, uint8_t parent, uint8_t port,
    usb_device_t *d) {
  *d=device(); return present && root==1 && parent==2 && port==3;
}
bool usb_get_enumeration_generation(uint32_t g, usb_enum_info_t *e) {
  *e=(usb_enum_info_t){.result=USB_ENUM_OK,.slot_id=4,.hub_port=3};
  return present && g==device().generation;
}
bool usb_midi_rx_owns_generation(uint32_t g) { assert(g==9); return production_owner; }
bool midi_output_get_info(uint32_t g, midi_output_info_t *o) {
  assert(g==9); *o=(midi_output_info_t){.state=MIDI_OUTPUT_IDLE}; return true;
}
bool xhci_bulk_in_stream_get_stats(uint8_t slot, xhci_bulk_in_stream_stats_t *s) {
  assert(slot==4);*s=(xhci_bulk_in_stream_stats_t){.started=raw_owner};return true;
}
bool xhci_bulk_out_async_get(uint8_t slot, xhci_bulk_out_async_info_t *s) {
  assert(slot==4);
  *s=(xhci_bulk_out_async_info_t){.state=!starts ? XHCI_BULK_OUT_ASYNC_IDLE :
    uncertain ? XHCI_BULK_OUT_ASYNC_UNCERTAIN : complete ?
    XHCI_BULK_OUT_ASYNC_COMPLETE : XHCI_BULK_OUT_ASYNC_PENDING};return true;
}
bool usb_midi_out_packet(const usb_midi_config_t *c, unsigned int cable,
    unsigned int cin, const uint8_t message[3], uint8_t packet[4]) {
  (void)c; assert(cable==0 && cin==0xb && message[0]==0xbf);
  memcpy(packet+1,message,3);packet[0]=cin;return true;
}
xhci_bulk_out_result_t xhci_bulk_out_async_start(uint8_t slot,
    const uint8_t *data, uint32_t length) {
  assert(slot==4 && length==4 && data[0]==0xb); starts++;return XHCI_BULK_OUT_OK;
}
bool xhci_bulk_out_async_reap(uint8_t slot, xhci_bulk_out_async_info_t *i) {
  (void)i;assert(slot==4);reaps++;return !uncertain;
}
xhci_bulk_in_arm_result_t xhci_bulk_in_stream_start(uint8_t slot) {
  assert(slot==4);starts++;return XHCI_BULK_IN_ARM_OK;
}
bool xhci_bulk_in_stream_read(uint8_t slot, xhci_bulk_in_info_t *i) {
  assert(slot==4);reads++;
  *i=(xhci_bulk_in_info_t){.slot_id=4,.completion_code=1,.received=4};
  return complete;
}
bool usb_lifecycle_arm_generation(uint32_t g) {
  assert(g==9);arms++;return !replacement;
}
bool usb_device_quiesce_development(uint32_t g,uint8_t slot) {
  assert(g==9 && slot==4);quiesces++;return true;
}
bool usb_lifecycle_get_run_info_generation(uint32_t g,usb_lifecycle_run_info_t *r) {
  assert(g==9);if (!arms) return false; *r=(usb_lifecycle_run_info_t){.generation=9,.slot_id=4,
    .state=retirement_failure ? USB_LIFECYCLE_RUN_FAILED : retired ?
    USB_LIFECYCLE_RUN_COMPLETE : USB_LIFECYCLE_RUN_ARMED};return true;
}
bool usb_dma_diag_start(uint32_t g,paddr_t pa,bool input,const uint8_t *d,uint32_t n) {
  assert(g==9 && pa==DEVELOPMENT_PA && n==4 && d[0]==0xb);
  assert(input==(DEVELOPMENT_PROCEDURE==DEV_EXACT_DMA_IN));starts++;return true;
}
bool usb_dma_diag_retire(uint32_t g) {assert(g==9);arms++;return !replacement;}
bool xhci_dma_diag_get(xhci_dma_diag_info_t *i) {
  *i=(xhci_dma_diag_info_t){.generation=9,.slot_id=4,.state=complete ?
    XHCI_DMA_DIAG_COMPLETE : uncertain ? XHCI_DMA_DIAG_UNCERTAIN : XHCI_DMA_DIAG_PENDING};
  return starts!=0;
}
void development_dma_status(void) { }
static void reset_fixture(void) {
  clock_us=0;claim=foreign_terminal=production_owner=raw_owner=false;
  present=true;complete=uncertain=retired=retirement_failure=replacement=false;
  starts=reads=arms=quiesces=reaps=policy_changes=0;
  log_used=0;log_text[0]=0;phase=INITIAL;prepared=false;
  target=(usb_device_t){0};
}
static void timing_tests(void) {
  foreground_timing_info_t info;
  foreground_timing_token_t old = foreground_timing_begin();
  foreground_timing_end(FOREGROUND_USB, old);
  assert(!clock_reads);
  foreground_timing_start();
  foreground_timing_end(FOREGROUND_USB, old);
  old = foreground_timing_begin();
  clock_us = 7;
  foreground_timing_end(FOREGROUND_USB, old);
  old = foreground_timing_begin();
  clock_us = 10;
  foreground_timing_end(FOREGROUND_USB, old);
  foreground_timing_read(&info);
  assert(info.active && info.rows[FOREGROUND_USB].calls == 2);
  assert(info.rows[FOREGROUND_USB].total_us == 10);
  assert(info.rows[FOREGROUND_USB].max_us == 7);
  foreground_timing_stop();
  uint64_t before = clock_reads;
  foreground_timing_end(FOREGROUND_USB, old);
  (void)foreground_timing_begin();
  assert(clock_reads == before);
  foreground_timing_start();
  foreground_timing_end(FOREGROUND_USB, old);
  foreground_timing_read(&info);
  assert(!info.rows[FOREGROUND_USB].calls);
  // A measurement crossing start/reset or stop is discarded.
  foreground_timing_end(FOREGROUND_TIMING_COUNT,
      foreground_timing_begin());
  foreground_timing_read(&info);
  for (unsigned int i = 0; i < FOREGROUND_TIMING_COUNT; i++)
    assert(!info.rows[i].calls);
  foreground_timing_stop();
  puts("Foreground timing: inactive path/epoch/reset/accumulation PASS");
}

int main(void) {
  reset_fixture();
  if (DEVELOPMENT_PROCEDURE==DEV_NONE) {
    timing_tests();
    development_prepare();development_step();
    assert(!starts && !policy_changes);
    puts("Development none: no diagnostic effects PASS");return 0;
  }
  reset_fixture();claim=true;development_prepare();development_step();
  assert(!starts && !policy_changes && phase==FINISHED);
  reset_fixture();foreign_terminal=true;development_prepare();
  assert(!starts && !policy_changes && phase==FINISHED);
  reset_fixture();production_owner=true;development_prepare();development_step();
  assert(!starts && !arms && phase==FINISHED);
  reset_fixture();raw_owner=true;development_prepare();development_step();
  assert(!starts && !arms && phase==FINISHED);
  reset_fixture();present=false;development_prepare();
  clock_us=30000001;development_step();
  assert(!starts && phase==FINISHED && strstr(log_text,"UNAVAILABLE"));
  reset_fixture();development_prepare();development_step();
  assert(starts==1 && phase==EXECUTING && policy_changes==1);
  complete=true;development_step();assert(phase==RETIRING && arms==1);
  development_step();assert(phase==RETIRING); // Pending is not reclaimed.
  retired=true;development_step();assert(phase==FINISHED);
  development_step();assert(starts==1 && arms==1);
  reset_fixture();development_prepare();development_step();
  uncertain=true;clock_us=DEVELOPMENT_DURATION_US+1;development_step();
  assert(arms==1 && phase==RETIRING && starts==1);
  retirement_failure=true;development_step();
  assert(phase==FINISHED && strstr(log_text,"uncertain ownership retained"));
  reset_fixture();development_prepare();development_step();
  replacement=true;development_step();
  assert(starts==1 && !quiesces && phase==FINISHED);
  puts("Development physical coordinator: claims/terminal/owners/discovery/pins/pending/uncertain retirement PASS");
}
