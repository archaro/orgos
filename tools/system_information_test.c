#include "process_reference_model.h"
// Production service, caches, grants, deferred control, clients and EL0
// presentation. Hardware and context/claim observations are modeled here.
#include <assert.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <orgos/system.h>
#include <orgos/ipc.h>
#include "ipc_internal.h"
#include "system_information.h"
#include "system_authority.h"
#include "system_control.h"
#include "application_authority.h"
#include "kernel_status.h"
#include "kernel_address.h"
#include "application_image.h"
#include "el0_context_diag.h"
#include "terminal.h"
#include "cache.h"
#include "pcie.h"
#include "gic.h"
#include "irq.h"
#include "uart.h"
#include "console_session.h"
#include "timer.h"
#include "syscall.h"
#include "usb.h"
#include "xhci.h"
#include "../userspace/applications/console/system_commands.h"

static bool available = true, idle_valid = true, msi_records_valid = true;
static bool msi_enabled=true;
static unsigned int parses, arms, clears, calls, starts, stops;
static unsigned int sender;
static int claim = -1, corrupt = -1, forced_length;
static unsigned char corruption;
static bool force_transport;
static orgos_ipc_result_t transport;
static el0_context_info_t contexts[PROCESS_CAPACITY];
static mmu_audit_info_t audit;
static fdt_info_t metadata = {.address=0x120000, .total_size=4096,
  .version=17, .last_compatible_version=16, .structure_offset=64,
  .strings_offset=2048, .reservations_offset=40,
  .structure_size=1984, .strings_size=512};
static fdt_pcie_dma_t dma = {.dma_cells={0x02000000,4,0,0,0,0,0xc0000000},
  .dma_cell_count=7,.child_address_cells=3,.parent_address_cells=2,.size_cells=2};
static const mmu_address_space_t idle = {.root_physical=0x1000};
static const mmu_address_space_t upper = {.table_count=12};
kernel_observation_t kernel_foreground_observation = {0xffff800000123400ULL,
  0xffff800000200000ULL};
static bool multi_catalogue, historical_unavailable;
static application_t fixture_console;
static int console_image_slot=-1;
static uint64_t replace_on_operation=UINT64_MAX;
static unsigned int replace_slot;
static const application_t fixture_application={.selector=APPLICATION_DIAGNOSTIC,
  .name="diagnostic",.image={.identity={{0x52,0x19,0xa3}},
  .text={.start=EL0_APP_TEXT_VA,.end=EL0_APP_TEXT_VA+5000,
    .mapping_end=EL0_APP_TEXT_VA+8192,.capacity_end=EL0_APP_TEXT_TOP},
  .constants={.start=EL0_APP_RODATA_VA,.end=EL0_APP_RODATA_VA+400,
    .mapping_end=EL0_APP_RODATA_VA+4096,.capacity_end=EL0_APP_RODATA_TOP},
  .entry=EL0_APP_TEXT_VA,.data_start=EL0_APP_DATA_VA,.data_size=24,
  .bss={EL0_APP_DATA_VA+24,EL0_APP_DATA_VA+444},
  .writable={EL0_APP_DATA_VA,EL0_APP_DATA_TOP},
  .stack={EL0_STACK_VA,EL0_STACK_TOP},.payload_size=12312}};
bool application_image_valid(const application_image_t *image) {
  return available && (image==&fixture_application.image ||
      (multi_catalogue && image==&fixture_console.image));
}
const application_t *application_catalogue_lookup(application_selector_t selector) {
  return selector==APPLICATION_DIAGNOSTIC ? &fixture_application :
      selector==APPLICATION_CONSOLE && multi_catalogue ? &fixture_console : NULL;
}
const application_t *application_image_owner(const application_image_t *image) {
  return !application_image_valid(image) ? NULL :
      image==&fixture_application.image ? &fixture_application : &fixture_console;
}
unsigned int application_catalogue_count(void) { return available ? (multi_catalogue ? 2U : 1U) : 0U; }
const application_t *application_catalogue_at(unsigned int index) {
  return !available ? NULL : index==0 ? &fixture_application :
      index==1 && multi_catalogue ? &fixture_console : NULL;
}
const user_space_t *el0_context_space(process_ref_t reference) {
  return el0_context_associated(reference) && !contexts[reference.slot].space_corrupt ?
      el0_context_slot_space(reference.slot) : NULL;
}
bool fdt_get_info(fdt_info_t *i) { *i=metadata; return available; }
bool fdt_get_pcie_dma(fdt_pcie_dma_t *i) { parses++; *i=dma; return available; }
uint64_t fdt_original_address(void) { return 0x100; }
bool kernel_ram_address(paddr_t p,size_t n,vaddr_t *v) {
  assert(p==metadata.address && n==metadata.total_size);
  *v=0xffffff8000120000ULL; return true;
}
bool kernel_physical_address(vaddr_t va,uint64_t n,paddr_t *pa) {
  (void)n;*pa=va&0x1fffff;return true;
}
bool mmu_translate(uint64_t va,mmu_translation_t *t) {
  *t=(mmu_translation_t){.physical_address=va&0x1fffff};return available;
}
bool mmu_translate_write(uint64_t va,mmu_translation_t *t) {
  return mmu_translate(va,t);
}
bool el0_context_foreground_quiescent(void) { return claim<0; }
bool el0_context_get_info(unsigned int id,el0_context_info_t *i) {
  if (id>=PROCESS_CAPACITY) return false;
  *i=contexts[id]; return true;
}
bool el0_context_instance_live(unsigned int id,uint64_t instance) {
  return id<PROCESS_CAPACITY && instance && contexts[id].instance==instance &&
      contexts[id].lifetime==EL0_INSTANCE_LIVE && !contexts[id].kernel_failures;
}
bool el0_context_user_memory_ready(unsigned int id) {
  return id<PROCESS_CAPACITY && contexts[id].state!=EL0_CONTEXT_EMPTY &&
      contexts[id].lifetime==EL0_INSTANCE_LIVE;
}
bool el0_context_syscall_owned(unsigned int id) { return claim==(int)id; }
bool el0_context_get_fault(process_ref_t reference,el0_context_fault_t *f) {
  unsigned int id = reference.slot;
  *f=(el0_context_fault_t){.evidence={.owner=EXECUTION_OWNER_PROCESS,.process={id,reference.instance},
      .entry=12,.captured=!historical_unavailable,.finalized=true,
      .instruction={.expected=true,.expected_pa=0}},.far_valid=true,
    .frame={.elr=0x800010100,.sp=EL0_STACK_TOP,.esr=0x96000004,
      .spsr=0x200,.far=0xface0000,.x={0xdeadbeefcafebabeULL}}};
  return available;
}
bool el0_context_get_timeout(process_ref_t reference,el0_context_timeout_t *t)
    {
  unsigned int id = reference.slot;
  (void)id;
  *t=(el0_context_timeout_t){.evidence={.owner=EXECUTION_OWNER_PROCESS,
      .process={id,reference.instance},.entry=12,.captured=!historical_unavailable,.finalized=true},.interrupted={.elr=0x800010200,
      .sp_el0=EL0_STACK_TOP,.spsr=0x200,.x={0xdeadbeefcafebabeULL}},
    .execution={.entry=12,.started=100,.deadline=110,.irq_at=111},.continued_at=112};
  return available;
}
bool el0_context_diag_get_info(unsigned int id,el0_context_diag_info_t *d) {
  *d=(el0_context_diag_info_t){.execution=contexts[id],.applicable=true,
    .stack_ok=true,.passed=true};return available;
}
bool cache_get_info(cache_info_t *i) {
  *i=(cache_info_t){.ctr_el0=0x3000c004,.data_line_size=64,
    .instruction_line_size=64};return available;
}
void mmu_get_info(mmu_info_t *i) {
  *i=(mmu_info_t){.sctlr=0x1005,.ttbr0=idle_valid?0x1000:0x2000,
    .ttbr1=0x3000,.tcr=0x12345678,.mair=0xff};
}
bool mmu_enabled(void) {return true;}
unsigned int mmu_physical_address_bits(void) {return 40;}
bool mmu_granule_4k_supported(void) {return true;}
const mmu_address_space_t *mmu_kernel_address_space(void) {return &idle;}
const mmu_address_space_t *mmu_high_address_space(void) {return &upper;}
bool mmu_kernel_valid(void) {return idle_valid;}
uint64_t kernel_read_vbar(void) {return 0xffffff8000080000ULL;}
void mmu_audit_read(mmu_audit_info_t *i) {*i=audit;}
void mmu_audit_start(void) {starts++;audit=(mmu_audit_info_t){.active=true};}
void mmu_audit_stop(void) {stops++;audit.active=false;}
void kernel_irq_arm(void) {assert(claim<0 && idle_valid);arms++;}
void kernel_irq_clear(void) {assert(claim<0 && idle_valid);clears++;}
static uint64_t irq_token=100;
static bool irq_present=true;
static unsigned int irq_process_slot,terminal_process_slot=1;
static uint64_t irq_process_instance=5;
bool kernel_irq_read(kernel_irq_record_t r[2]) {
  memset(r,0,sizeof(kernel_irq_record_t)*2);
  for(unsigned int i=0;i<2;i++) r[i]=(kernel_irq_record_t){
    .observed=irq_present,.sequence=irq_token,
    .execution={.owner=i?EXECUTION_OWNER_PROCESS:EXECUTION_OWNER_KERNEL,
      .process={i?irq_process_slot:0,i?irq_process_instance:0},.entry=i?12:0,.captured=true},
    .complete=true,.verified=true,.source=i?30:153,
    .entry=0xffffff8000080000ULL,.handler=0xffffff8000081000ULL,
    .handler_pa=0x81000,.sp=0xffffff8000100000ULL,.stack_pa=0xffff0,
    .frame={.elr=0x800010300,.sp=EL0_STACK_TOP,.spsr=0x200,
      .x={0xdeadbeefcafebabeULL}},.count_before=4,.count_after=5,
    .redirected=i!=0,.continuation={.elr=0xffffff8000082000ULL,
      .sp=0xffffff8000100000ULL,.spsr=5}};
  return available;
}
uint64_t irq_count(void) {return 123;}
uint32_t uart_rx_overruns(void) {return 4;}
uint32_t uart_rx_discards(void) {return 5;}
uint32_t irq_pcie_msi_count(void) {return 41;}
uint32_t irq_pcie_msi_hardware_count(void) {return 40;}
bool irq_pcie_msi_last_valid(void) {return available;}
uint32_t irq_pcie_msi_last_status(void) {return 0x10001;}
uint64_t irq_pcie_msi_last_time_us(void) {return 77;}
void execution_watchdog_read(execution_watchdog_info_t *w) {
  *w=(execution_watchdog_info_t){.ready=true,.frequency=1000000,
    .budget_ticks=10000,.arms=20,.returns=18,.timeouts=2,.stale_irqs=3};
}
terminal_info_t terminal_get_info(void) {
  return (terminal_info_t){.state=TERMINAL_RECLAIM_PENDING,.context_id=terminal_process_slot,
    .instance=contexts[terminal_process_slot].instance,.transitions=17};
}
void pcie_probe(pcie_info_t *p) {
  if(!available) {*p=(pcie_info_t){.status=0xdead,.revision=0xbeef};return;}
  *p=(pcie_info_t){.status=0xdead,.revision=0xbeef,.root_complex=true,
    .link_up=true,.root_vendor=0x14e4,.root_device=0x2711,
    .secondary_bus=1,.subordinate_bus=1,.endpoint_present=true,
    .endpoint_vendor=0x1106,.endpoint_device=0x3483,.endpoint_class=0x0c0330,
    .endpoint_bar0=0x60000004,.endpoint_bar1=6};
}
bool pcie_xhci_ready(void) {return available;}
bool pcie_dma_probe(pcie_dma_info_t *p) {
  *p=(pcie_dma_info_t){.misc_ctrl=17U<<27,.bar2_lo=17,.bar2_hi=1};return available;
}
void pcie_dma_window_read(pcie_dma_window_t *p) {
  *p=(pcie_dma_window_t){.configured=true,.bus_base=0x100000000ULL,
    .aperture_bytes=0x100000000ULL,.software_limit_bytes=0xc0000000};
}
bool pcie_xhci_get_interrupt_info(pcie_xhci_interrupt_info_t *p) {
  *p=(pcie_xhci_interrupt_info_t){.interrupt_line=0xff,.interrupt_pin=1,
    .capabilities_present=true,.msi_present=true,.msi_enabled=true,
    .msi_64bit=true,.msix_present=true,.msix_masked=true,.capabilities_scanned=4,
    .msi_offset=0x80,.msix_offset=0x90,.msi_control=0x81,.msix_control=0x4000};
  return available;
}
bool pcie_msi_host_probe(pcie_msi_host_info_t *p) {
  *p=(pcie_msi_host_info_t){.revision=0x303,.target_lo=0xfffffffd,
    .target_hi=0xf,.data_config=0xffe06540,.interrupt_status=1};return available;
}
bool gic_get_pcie_msi_info(gic_pcie_msi_info_t *p) {
  *p=(gic_pcie_msi_info_t){.enabled=true,.pending=true,.priority=0xa0,.targets=1};
  return available;
}
bool usb_service_available(void) {return available;}
bool usb_msi_notification_get_info(usb_msi_notification_info_t *p) {
  *p=(usb_msi_notification_info_t){40,39,38,37};return available;
}
bool usb_msi_mode_get_info(usb_msi_mode_info_t *p) {
  *p=(usb_msi_mode_info_t){.enabled=msi_enabled,.rearms=123,.fault_stage=7,
    .response_samples=10,.response_total_us=200,.response_max_us=40,
    .fault_host_pending=0xface,.last_rearm_iman=3,.last_rearm_erdp=0x123456780,
    .last_rearm_valid=msi_records_valid,.fault_host_valid=msi_records_valid};
  return available;
}
bool usb_event_dispatch_get_stats(usb_event_dispatch_stats_t *p) {
  *p=(usb_event_dispatch_stats_t){.calls=20,.idle=12,.progress=7,.errors=1,
    .zero_us=5,.total_us=100,.max_us=20};return available;
}
bool xhci_event_latency_get_stats(xhci_event_latency_stats_t *p) {
  *p=(xhci_event_latency_stats_t){.foreground_events=10,.correlated_events=9,
    .foreground_samples=9,.latency_total_us=90,.latency_max_us=20,
    .foreground_latency_us=90};return available;
}
orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint,uint64_t operation,
    const void *request,size_t length,void *reply,size_t capacity) {
  calls++;
  if (operation==replace_on_operation) {
    contexts[replace_slot].instance++;
    replace_on_operation=UINT64_MAX;
  }
  if(force_transport) return transport;
  if(endpoint!=6) return (orgos_ipc_result_t){SYSCALL_ENOSYS,0};
  ipc_result_t r=ipc_system(sender,operation,request,length,reply,capacity);
  if(!r.status && corrupt>=0 && (size_t)corrupt<r.length)
    ((unsigned char *)reply)[corrupt]=corruption;
  return (orgos_ipc_result_t){r.status,forced_length? (size_t)forced_length:r.length};
}
// Retained EL1 PCI dispatcher: invalid text must never reach hardware tests.
static bool trusted_print;
static unsigned int mode_writes;
void console_puts(const char *s) {(void)s;assert(trusted_print);}
void console_putc(char c) {(void)c;assert(trusted_print);}
void console_putu32(uint32_t n) {(void)n;assert(trusted_print);}
void console_printf(const char *fmt,...) {
  assert(trusted_print);
  if(strncmp(fmt,"ipc FAIL:",9)==0) {
    va_list args;va_start(args,fmt);vprintf(fmt,args);va_end(args);
  }
}
bool usb_msi_mode_set(bool enabled) {
  mode_writes++;
  if(enabled && msi_enabled)return false;
  msi_enabled=enabled;return true;
}
bool pcie_phys_to_dma(uint64_t p,uint64_t n,uint64_t *b) {
  (void)p;(void)n;(void)b;abort();
}
pcie_msi_prepare_result_t pcie_msi_host_prepare(void) {abort();}
bool gic_prepare_pcie_msi(void) {abort();}
bool gic_pcie_msi_test_trigger(void) {abort();}
void gic_pcie_msi_test_finish(void) {abort();}
void gic_enable_irq(uint32_t id) {(void)id;abort();}
bool pcie_msi_host_unmask_vector0(void) {abort();}
uint32_t pcie_msi_host_irq_quiesce(void) {abort();}
bool pcie_xhci_msi_program(void) {abort();}
bool pcie_xhci_msi_set_enabled(bool enabled) {(void)enabled;abort();}
bool xhci_msi_test_set_enabled(bool enabled) {(void)enabled;abort();}
xhci_noop_result_t xhci_noop(xhci_noop_info_t *i) {(void)i;abort();}
uint64_t timer_now_us(void) {static uint64_t ticks;return ++ticks;}
void timer_delay_ms(uint32_t n) {(void)n;abort();}

// Narrow architecture model for the actual system IPC diagnostic sequence.
static exception_frame_t diagnostic_frames[PROCESS_CAPACITY];
static unsigned char diagnostic_stacks[PROCESS_CAPACITY][EL0_STACK_BYTES];
static unsigned char diagnostic_data[PROCESS_CAPACITY][EL0_APP_DATA_BYTES];
static uint64_t diagnostic_instance=100;
const user_space_t *el0_context_slot_space(unsigned int id) {
  static user_space_t descriptions[PROCESS_CAPACITY];
  if (id>=PROCESS_CAPACITY || contexts[id].state==EL0_CONTEXT_EMPTY) return NULL;
  descriptions[id].image=(int)id==console_image_slot ? &fixture_console.image : &test_application()->image;
  descriptions[id].stack.alias=diagnostic_stacks[id];
  descriptions[id].writable.alias=diagnostic_data[id];
  return &descriptions[id];
}
const user_space_t *el0_context_memory_space(unsigned int id) {
  return el0_context_user_memory_ready(id) ? el0_context_slot_space(id) : NULL;
}
process_result_t el0_context_destroy(process_ref_t reference) {
  unsigned int id = reference.slot;
  if (!el0_context_associated(reference) || claim>=0 ||
      contexts[id].lifetime!=EL0_INSTANCE_TERMINATED ||
      contexts[id].reclamation!=INSTANCE_RECLAIM_COMPLETE)
    return PROCESS_REJECTED;
  system_authority_revoke(id,contexts[id].instance);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,id,contexts[id].instance);
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,id,contexts[id].instance);
  contexts[id]=(el0_context_info_t){0};
  diagnostic_frames[id]=(exception_frame_t){0};
  return PROCESS_OK;
}
static bool diagnostic_start(unsigned int id,el0_workload_t workload,
    const exception_frame_t *frame) {
  if(id>=PROCESS_CAPACITY || claim>=0 || contexts[id].state!=EL0_CONTEXT_EMPTY)return false;
  contexts[id]=(el0_context_info_t){.state=EL0_CONTEXT_READY,.workload=workload,
    .instance=++diagnostic_instance,.lifetime=EL0_INSTANCE_LIVE,
    .space_allocated=true,.address_space_ok=true,.stack_mapping={.checked=true,.valid=true}};
  diagnostic_frames[id]=*frame;
  memset(diagnostic_stacks[id],0,sizeof(diagnostic_stacks[id]));
  return true;
}
process_result_t el0_context_create_diagnostic(unsigned int id,
    const application_t *application,
    const exception_frame_t *frame,process_ref_t *created) {
  if (application!=&fixture_application || !el0_context_empty(id))
    return PROCESS_REJECTED;
  if (!diagnostic_start(id,EL0_WORKLOAD_DIAGNOSTIC,frame)) return PROCESS_FAILED;
  if (created) *created=test_reference(id);
  return PROCESS_OK;
}
process_result_t el0_context_create_application(unsigned int id,
    const application_t *application,
    process_ref_t *created) {
  if (application!=&fixture_application || !el0_context_empty(id))
    return PROCESS_REJECTED;
  exception_frame_t frame={.sp=EL0_STACK_TOP,.sp_el0=EL0_STACK_TOP};
  frame.x[8]=SYSCALL_NOP;
  if (!diagnostic_start(id,EL0_WORKLOAD_APPLICATION,&frame)) return PROCESS_FAILED;
  if (created) *created=test_reference(id);
  return PROCESS_OK;
}
bool el0_context_resume(process_ref_t reference) {
  unsigned int id = reference.slot;
  if (!el0_context_associated(reference)) return false;
  if(id>=PROCESS_CAPACITY || claim>=0 || (contexts[id].state!=EL0_CONTEXT_READY &&
      contexts[id].state!=EL0_CONTEXT_YIELDED))return false;
  // The console exits after its startup syscall receives a substituted error.
  // Model that edge instead of pretending every resume returns another NOP.
  if(contexts[id].state==EL0_CONTEXT_YIELDED &&
      contexts[id].workload==EL0_WORKLOAD_APPLICATION)
    diagnostic_frames[id].x[8]=SYSCALL_EXIT;
  contexts[id].resumptions++;
  contexts[id].state=EL0_CONTEXT_SYSCALL;
  return true;
}
bool el0_context_get_frame(unsigned int id,exception_frame_t *f) {
  if(id>=PROCESS_CAPACITY)return false;
  *f=diagnostic_frames[id];return true;
}
bool el0_context_syscall_begin(unsigned int id,el0_syscall_request_t *call) {
  if(id>=PROCESS_CAPACITY || claim>=0 || contexts[id].state!=EL0_CONTEXT_SYSCALL)return false;
  claim=(int)id;call->operation=diagnostic_frames[id].x[8];
  memcpy(call->arguments,diagnostic_frames[id].x,sizeof(call->arguments));
  return true;
}
bool el0_context_syscall_complete(unsigned int id,int64_t status,uint64_t result) {
  if(claim!=(int)id)return false;
  diagnostic_frames[id].x[0]=(uint64_t)status;
  diagnostic_frames[id].x[1]=status?0:result;
  contexts[id].state=EL0_CONTEXT_YIELDED;claim=-1;return true;
}
bool el0_context_terminate(process_ref_t reference) {
  unsigned int id = reference.slot;
  uint64_t instance = reference.instance;
  if(claim>=0 || id>=PROCESS_CAPACITY || contexts[id].instance!=instance)return false;
  if(contexts[id].lifetime==EL0_INSTANCE_TERMINATED)return true;
  if(!el0_context_instance_live(id,instance))return false;
  contexts[id].lifetime=EL0_INSTANCE_TERMINATED;
  contexts[id].termination=EL0_TERMINATION_TRUSTED;
  contexts[id].state=EL0_CONTEXT_EXITED;
  contexts[id].reclamation=INSTANCE_RECLAIM_COMPLETE;
  system_authority_revoke(id,instance);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,id,instance);
  application_authority_revoke(APPLICATION_GRANT_USB_POLICY,id,instance);
  return true;
}
uint64_t mmu_current_root(void) {return idle.root_physical;}
bool syscall_service(process_ref_t reference) {
  unsigned int id = reference.slot;(void)id;abort();}
__attribute__((noreturn)) void exception_panic(uint64_t v,uint64_t e,
    uint64_t pc,uint64_t far,uint64_t pstate) {
  (void)v;(void)e;(void)pc;(void)far;(void)pstate;abort();
}
// Unused endpoint domains must not execute in this diagnostic slice.
#define UNUSED_ENDPOINT(name) \
  ipc_result_t name(unsigned int id,uint64_t op,const unsigned char *q, \
      size_t n,unsigned char *p,size_t cap) { \
    (void)id;(void)op;(void)q;(void)n;(void)p;(void)cap;abort(); \
  }
UNUSED_ENDPOINT(ipc_console)
UNUSED_ENDPOINT(ipc_time)
UNUSED_ENDPOINT(ipc_memory)
void system_ipc_diagnostic_test(void);
static void begin(unsigned int id) {
  assert(claim<0);sender=id;claim=(int)id;contexts[id].state=EL0_CONTEXT_SYSCALL;
}
static void end(void) {assert(claim>=0);contexts[claim].state=EL0_CONTEXT_YIELDED;claim=-1;}
static void grants(void) {
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  assert(system_irq_authority_grant(test_reference(0)));
  assert(system_audit_authority_grant(test_reference(0)));
}
static void put32(unsigned char *p,uint32_t v) {
  for(unsigned int i=0;i<4;i++)p[i]=v>>(8*i);
}
static void put64(unsigned char *p,uint64_t v) {
  for(unsigned int i=0;i<8;i++)p[i]=v>>(8*i);
}
static uint64_t u64(const unsigned char *p) {
  uint64_t n=0;for(unsigned int i=0;i<8;i++)n|=(uint64_t)p[i]<<(8*i);return n;
}
static ipc_result_t transfer(uint64_t op,const unsigned char *request,
    size_t length,size_t capacity,int64_t expected) {
  unsigned char reply[258];memset(reply,0xa7,sizeof(reply));
  ipc_result_t r=ipc_system(sender,op,request,length,reply+1,capacity);
  if (r.status!=expected) fprintf(stderr,
      "operation %llu length %zu capacity %zu: status %lld expected %lld\n",
      (unsigned long long)op,length,capacity,(long long)r.status,
      (long long)expected);
  assert(r.status==expected && reply[0]==0xa7 && reply[257]==0xa7);
  if(expected) assert(!r.length);
  for(size_t i=r.length+1;i<sizeof(reply);i++) assert(reply[i]==0xa7);
  return r;
}
static void focused(void) {
  begin(1);
  assert(orgos_system_get_pci().call.status==0);
  assert(orgos_system_get_irq().info.handled==123);
  assert(orgos_system_get_terminal().info.state==3);
  assert(orgos_system_get_process_slot(0).instance==5);
  assert(orgos_system_get_cache_registers().call.status==SYSCALL_EACCES);
  assert(orgos_system_request_irq(1).call.status==SYSCALL_EACCES);
  assert(orgos_system_set_audit_control(1).call.status==SYSCALL_EACCES);
  end();
  begin(0);
  orgos_system_cache_result_t cache=orgos_system_get_cache();
  assert(!cache.call.status);
  if(available)assert(cache.info.data_line==64 && cache.info.data_enabled);
  assert(orgos_system_get_fdt_info().result==(available?0U:1U));
  orgos_system_fdt_dma_result_t d=orgos_system_get_fdt_dma();
  if(available) {
    assert(d.info.decoded && d.info.decoded_bytes==0xc0000000);
    assert(orgos_system_get_fdt_dma_decoded().info.bus_base==0x400000000ULL);
    assert(orgos_system_get_pci_dma().info.bus_base==0x100000000ULL);
    assert(orgos_system_get_fdt_dma_cell(7).result==IPC_SYSTEM_END);
    assert(orgos_system_get_fdt_dma_cell(8).call.status==SYSCALL_EINVAL);
    assert(orgos_system_get_fdt_dma_cell(40).call.status==SYSCALL_EINVAL);
    assert(orgos_system_get_pci_interrupts().info.msi_64bit);
    assert(orgos_system_get_msi_irq().info.notifications==38);
    assert(orgos_system_get_msi_mode().info.rearms==123);
    assert(orgos_system_get_msi_timing().info.total_us==200);
    assert(orgos_system_get_event_dispatch().info.calls==20);
    assert(orgos_system_get_event_latency().info.latency_total_us==90);
    assert(orgos_system_get_msi_mode_registers().info.last_rearm_erdp==0x123456780);
    msi_records_valid=false;
    orgos_system_msi_mode_registers_result_t absent=orgos_system_get_msi_mode_registers();
    assert(!absent.info.rearm_valid && !absent.info.last_rearm_erdp &&
        !absent.info.fault_pending_valid && !absent.info.fault_pending);
    msi_records_valid=true;
    assert(orgos_system_get_irq_record(1).info.redirected);
    assert(!orgos_system_get_irq_record(0).info.redirected);
    assert(orgos_system_get_process_fault(0,5).info.esr==0x96000004);
    assert(orgos_system_get_process_timeout(0,5).info.deadline==110);
    assert(orgos_system_get_application_layout().info.text_copy==0);
    assert(orgos_system_get_application_layout().info.text_occupied==5000);
    assert(orgos_system_get_application_layout().info.text_mapped==8192);
    assert(orgos_system_get_application_region(0).info.copy_end==0);
    assert(!orgos_system_get_application_region(3).info.occupied_known);
    assert(orgos_system_get_application_region(4).result==IPC_SYSTEM_END);
    assert(orgos_system_get_terminal_owner().info.reclamation==1);
  }
  assert(orgos_system_get_process_mapping(0,4).result==IPC_SYSTEM_STALE);
  assert(orgos_system_get_process_mapping(0,0).call.status==SYSCALL_EINVAL);
  unsigned char req[16]={0};put32(req,0);put64(req+8,4);
  unsigned char reply[256];memset(reply,0xcc,sizeof(reply));
  ipc_result_t raw=ipc_system(0,12,req,16,reply,sizeof(reply));
  assert(raw.status==0 && u64(reply)==3);
  for(size_t i=8;i<raw.length;i++)assert(reply[i]==0);
  end();
}
static void controls(void) {
  begin(0);
  orgos_system_irq_request_result_t r=orgos_system_request_irq(1);
  assert(!r.call.status && r.info.outcome==IPC_SYSTEM_CONTROL_PENDING);
  unsigned int before=arms;
  system_control_step();assert(arms==before); // Claim must be released first.
  r=orgos_system_request_irq(2);
  assert(r.info.outcome==IPC_SYSTEM_CONTROL_REJECTED && r.info.reason==3);
  end();system_control_step();assert(arms==before+1);
  begin(0);assert(orgos_system_get_irq_request_status().info.outcome==2);
  assert(orgos_system_request_irq(2).info.outcome==1);
  end();system_control_step();assert(clears==1);
  begin(0);assert(orgos_system_request_irq(1).info.outcome==1);end();
  idle_valid=false;system_control_step();idle_valid=true;
  assert(arms==before+1);
  begin(0);assert(orgos_system_get_irq_request_status().info.outcome==3);
  assert(orgos_system_request_irq(1).info.outcome==1);end();
  system_authority_revoke(0,5);system_control_step();assert(arms==before+1);
  assert(system_irq_authority_grant(test_reference(0)));assert(system_audit_authority_grant(test_reference(0)));
  begin(0);assert(orgos_system_get_irq_request_status().info.outcome==5);
  assert(orgos_system_request_irq(1).info.outcome==1);end();
  contexts[0].lifetime=EL0_INSTANCE_TERMINATED;system_control_step();
  assert(arms==before+1);system_authority_revoke(0,5);
  contexts[0].instance=7;contexts[0].lifetime=EL0_INSTANCE_LIVE;
  begin(0);assert(orgos_system_request_irq(1).call.status==SYSCALL_EACCES);end();
  assert(system_irq_authority_grant(test_reference(0)));assert(system_audit_authority_grant(test_reference(0)));
  system_authority_revoke(0,5); // Stale revocation cannot clear replacement.
  begin(0);assert(orgos_system_get_irq_request_status().info.outcome==0);
  assert(orgos_system_set_audit_control(1).info.active);
  audit.calls=10;audit.total_us=55;
  assert(orgos_system_set_audit_control(1).info.calls==0); // Restart resets.
  audit.calls=11;audit.total_us=66;
  assert(!orgos_system_set_audit_control(2).info.active);
  assert(orgos_system_get_audit().info.calls==11);
  assert(!orgos_system_set_audit_control(2).info.active); // Stop retains.
  assert(orgos_system_get_audit().info.total_us==66);
  assert(orgos_system_set_audit_control(1).info.active);end();
  system_authority_revoke(0,7);assert(audit.active); // Global lifetime unchanged.
  assert(system_audit_authority_grant(test_reference(1)));
  begin(1);assert(!orgos_system_set_audit_control(2).info.active);end();
  system_authority_revoke(1,6);
  assert(system_irq_authority_grant(test_reference(0)));assert(system_audit_authority_grant(test_reference(0)));
  // Replacement receives a fresh grant before the old request can run.
  begin(0);assert(orgos_system_request_irq(1).info.outcome==1);end();
  system_authority_revoke(0,7);contexts[0].instance=9;
  assert(system_irq_authority_grant(test_reference(0)));assert(system_audit_authority_grant(test_reference(0)));
  system_control_step();assert(arms==before+1);
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,5);
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  begin(0);assert(orgos_system_get_irq_request_status().info.outcome==0);
  uint64_t observed=orgos_system_get_process_slot(1).instance;end();
  contexts[1].instance=10; // Separate foreground admission between requests.
  begin(0);
  assert(orgos_system_get_process_mapping(1,observed).result==IPC_SYSTEM_STALE);
  end();application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,9);
}

static void wire_shapes(void) {
  begin(0);
  unsigned char req[17]={0};
  const struct {uint64_t op;size_t length,size;unsigned int access;} shapes[]={
    {0,0,72,0},
    {1,0,32,1},
    {2,0,64,0},
    {3,8,32,1},
    {4,0,40,1},
    {5,0,64,0},
    {6,0,24,1},
    {7,0,112,0},
    {8,8,248,1},
    {9,8,40,2},
    {10,0,40,2},
    {11,16,IPC_SYSTEM_PROCESS_SIZE,0},
    {12,16,168,1},
    {13,16,88,1},
    {14,16,88,1},
    {15,16,88,1},
    {16,0,48,0},
    {17,0,48,1},
    {18,0,104,0},
    {19,0,136,1},
    {20,0,192,0},
    {21,8,152,1},
    {22,0,48,0},
    {23,8,48,3},
    {24,0,104,0},
    {25,0,48,1},
    {26,0,104,1},
    {27,0,88,0},
    {28,0,40,1},
    {29,0,48,1},
    {30,0,80,0},
    {31,0,88,1},
    {32,0,136,0},
    {33,0,32,0},
    {34,0,48,1},
    {35,0,64,0},
    {36,0,112,0},
    {37,0,80,0},
  };
  for(size_t i=0;i<sizeof(shapes)/sizeof(shapes[0]);i++) {
    memset(req,0,sizeof(req));
    if(shapes[i].length==16)put64(req+8,5);
    if(shapes[i].access>=2)put32(req,1);
    unsigned int a=arms,b=starts,c=stops;
    if(shapes[i].length)
      transfer(shapes[i].op,req,shapes[i].length-1,shapes[i].size,SYSCALL_EINVAL);
    transfer(shapes[i].op,req,shapes[i].length+1,shapes[i].size,SYSCALL_EINVAL);
    transfer(shapes[i].op,req,shapes[i].length,shapes[i].size-1,SYSCALL_ENOBUFS);
    if(shapes[i].length) {
      req[4]=1;
      transfer(shapes[i].op,req,shapes[i].length,shapes[i].size,SYSCALL_EINVAL);
      req[4]=0;
    }
    assert(arms==a && starts==b && stops==c);
    assert(orgos_system_get_irq_request_status().info.outcome==0);
  }
  transfer(UINT64_MAX-1,NULL,0,256,SYSCALL_ENOSYS);
  transfer(1ULL<<32,NULL,0,256,SYSCALL_ENOSYS);
  transfer((1ULL<<32)|23,NULL,0,256,SYSCALL_ENOSYS);
  memset(req,0,sizeof(req));put32(req,3);
  transfer(9,req,8,40,SYSCALL_EINVAL);
  transfer(23,req,8,48,SYSCALL_EINVAL);
  put32(req,41);transfer(3,req,8,32,SYSCALL_EINVAL);
  put32(req,3);transfer(8,req,8,248,SYSCALL_EINVAL);
  put32(req,5);transfer(21,req,8,152,SYSCALL_EINVAL);
  put32(req,PROCESS_CAPACITY);put64(req+8,5);transfer(11,req,16,IPC_SYSTEM_PROCESS_SIZE,SYSCALL_EINVAL);
  end();begin(1);
  for(size_t i=0;i<sizeof(shapes)/sizeof(shapes[0]);i++)if(shapes[i].access)
    transfer(shapes[i].op,NULL,0,0,SYSCALL_EACCES);
  end();
}
static void client_shapes(void) {
  begin(0);
  { orgos_system_fdt_info_result_t r=orgos_system_get_fdt_info();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=71;assert(orgos_system_get_fdt_info().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_fdt_info().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_fdt_info().call.bad_reply);corrupt=-1;
  { orgos_system_fdt_addresses_result_t r=orgos_system_get_fdt_addresses();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=31;assert(orgos_system_get_fdt_addresses().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_fdt_addresses().call.bad_reply);corrupt=-1;
  { orgos_system_fdt_dma_result_t r=orgos_system_get_fdt_dma();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=63;assert(orgos_system_get_fdt_dma().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_fdt_dma().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_fdt_dma().call.bad_reply);corrupt=-1;
  { orgos_system_fdt_dma_decoded_result_t r=orgos_system_get_fdt_dma_decoded();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=39;assert(orgos_system_get_fdt_dma_decoded().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_fdt_dma_decoded().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_fdt_dma_decoded().call.bad_reply);corrupt=-1;
  { orgos_system_cache_result_t r=orgos_system_get_cache();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=63;assert(orgos_system_get_cache().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_cache().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_cache().call.bad_reply);corrupt=-1;
  { orgos_system_cache_registers_result_t r=orgos_system_get_cache_registers();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=23;assert(orgos_system_get_cache_registers().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_cache_registers().call.bad_reply);corrupt=-1;
  { orgos_system_irq_result_t r=orgos_system_get_irq();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=111;assert(orgos_system_get_irq().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_irq().call.bad_reply);corrupt=-1;
  corrupt=23;corruption=0xff;assert(orgos_system_get_irq().call.bad_reply);corrupt=-1;
  { orgos_system_process_result_t r=orgos_system_get_process(0, 5);
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=103;assert(orgos_system_get_process(0, 5).call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_process(0, 5).call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_process(0, 5).call.bad_reply);corrupt=-1;
  { orgos_system_process_mapping_result_t r=orgos_system_get_process_mapping(0, 5);
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=143;assert(orgos_system_get_process_mapping(0, 5).call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_process_mapping(0, 5).call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_process_mapping(0, 5).call.bad_reply);corrupt=-1;
  { orgos_system_process_fault_result_t r=orgos_system_get_process_fault(0, 5);
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=79;assert(orgos_system_get_process_fault(0, 5).call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_process_fault(0, 5).call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_process_fault(0, 5).call.bad_reply);corrupt=-1;
  { orgos_system_process_timeout_result_t r=orgos_system_get_process_timeout(0, 5);
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=87;assert(orgos_system_get_process_timeout(0, 5).call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_process_timeout(0, 5).call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_process_timeout(0, 5).call.bad_reply);corrupt=-1;
  { orgos_system_process_diagnostic_result_t r=orgos_system_get_process_diagnostic(0, 5);
    assert(!r.call.status && !r.call.bad_reply);
#if !ORGOS_DEVELOPMENT
    assert(!r.info.applicable && !r.info.passed);
#endif
  }
  forced_length=87;assert(orgos_system_get_process_diagnostic(0, 5).call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_process_diagnostic(0, 5).call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_process_diagnostic(0, 5).call.bad_reply);corrupt=-1;
  { orgos_system_terminal_result_t r=orgos_system_get_terminal();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=47;assert(orgos_system_get_terminal().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_terminal().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_terminal().call.bad_reply);corrupt=-1;
  { orgos_system_terminal_owner_result_t r=orgos_system_get_terminal_owner();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=47;assert(orgos_system_get_terminal_owner().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_terminal_owner().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_terminal_owner().call.bad_reply);corrupt=-1;
  { orgos_system_mapping_result_t r=orgos_system_get_mapping();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=95;assert(orgos_system_get_mapping().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_mapping().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_mapping().call.bad_reply);corrupt=-1;
  { orgos_system_mapping_registers_result_t r=orgos_system_get_mapping_registers();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=103;assert(orgos_system_get_mapping_registers().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_mapping_registers().call.bad_reply);corrupt=-1;
  { orgos_system_application_layout_result_t r=orgos_system_get_application_layout();
    assert(!r.call.status && !r.call.bad_reply);
    if (r.result==IPC_SYSTEM_AVAILABLE)
      assert(r.info.application_selector==APPLICATION_DIAGNOSTIC &&
          !memcmp(r.info.image_identity,fixture_application.image.identity.bytes,32)); }
  forced_length=191;assert(orgos_system_get_application_layout().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_application_layout().call.bad_reply);corrupt=-1;
  corrupt=151;corruption=0xff;assert(orgos_system_get_application_layout().call.bad_reply);corrupt=-1;
  { orgos_system_audit_result_t r=orgos_system_get_audit();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=47;assert(orgos_system_get_audit().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_audit().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_audit().call.bad_reply);corrupt=-1;
  { orgos_system_pci_result_t r=orgos_system_get_pci();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=103;assert(orgos_system_get_pci().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_pci().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_pci().call.bad_reply);corrupt=-1;
  { orgos_system_pci_registers_result_t r=orgos_system_get_pci_registers();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=39;assert(orgos_system_get_pci_registers().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_pci_registers().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_pci_registers().call.bad_reply);corrupt=-1;
  { orgos_system_pci_dma_result_t r=orgos_system_get_pci_dma();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=103;assert(orgos_system_get_pci_dma().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_pci_dma().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_pci_dma().call.bad_reply);corrupt=-1;
  { orgos_system_pci_interrupts_result_t r=orgos_system_get_pci_interrupts();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=87;assert(orgos_system_get_pci_interrupts().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_pci_interrupts().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_pci_interrupts().call.bad_reply);corrupt=-1;
  { orgos_system_pci_interrupt_registers_result_t r=orgos_system_get_pci_interrupt_registers();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=39;assert(orgos_system_get_pci_interrupt_registers().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_pci_interrupt_registers().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_pci_interrupt_registers().call.bad_reply);corrupt=-1;
  { orgos_system_msi_host_result_t r=orgos_system_get_msi_host();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=47;assert(orgos_system_get_msi_host().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_msi_host().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_msi_host().call.bad_reply);corrupt=-1;
  { orgos_system_msi_irq_result_t r=orgos_system_get_msi_irq();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=71;assert(orgos_system_get_msi_irq().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_msi_irq().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_msi_irq().call.bad_reply);corrupt=-1;
  { orgos_system_msi_irq_registers_result_t r=orgos_system_get_msi_irq_registers();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=79;assert(orgos_system_get_msi_irq_registers().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_msi_irq_registers().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_msi_irq_registers().call.bad_reply);corrupt=-1;
  { orgos_system_msi_mode_result_t r=orgos_system_get_msi_mode();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=135;assert(orgos_system_get_msi_mode().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_msi_mode().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_msi_mode().call.bad_reply);corrupt=-1;
  { orgos_system_msi_timing_result_t r=orgos_system_get_msi_timing();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=31;assert(orgos_system_get_msi_timing().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_msi_timing().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_msi_timing().call.bad_reply);corrupt=-1;
  { orgos_system_msi_mode_registers_result_t r=orgos_system_get_msi_mode_registers();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=31;assert(orgos_system_get_msi_mode_registers().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_msi_mode_registers().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_msi_mode_registers().call.bad_reply);corrupt=-1;
  { orgos_system_event_dispatch_result_t r=orgos_system_get_event_dispatch();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=63;assert(orgos_system_get_event_dispatch().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_event_dispatch().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_event_dispatch().call.bad_reply);corrupt=-1;
  { orgos_system_event_latency_result_t r=orgos_system_get_event_latency();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=111;assert(orgos_system_get_event_latency().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_event_latency().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_event_latency().call.bad_reply);corrupt=-1;
  { orgos_system_msi_rearm_result_t r=orgos_system_get_msi_rearm();
    assert(!r.call.status && !r.call.bad_reply); }
  forced_length=79;assert(orgos_system_get_msi_rearm().call.bad_reply);forced_length=0;
  corrupt=4;corruption=1;assert(orgos_system_get_msi_rearm().call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;assert(orgos_system_get_msi_rearm().call.bad_reply);corrupt=-1;
  corrupt=8;corruption=1;
  assert(orgos_system_get_fdt_dma_cell(0).call.bad_reply);
  assert(orgos_system_get_irq_record(0).call.bad_reply);
  assert(orgos_system_get_application_region(0).call.bad_reply);
  corrupt=-1;
  corrupt=0;corruption=99;assert(orgos_system_get_cache().call.bad_reply);
  corrupt=-1;
  force_transport=true; transport=(orgos_ipc_result_t){SYSCALL_EACCES,0};
  assert(orgos_system_get_cache().call.status==SYSCALL_EACCES);
  assert(!orgos_system_get_cache().call.bad_reply);
  transport.length=1;assert(orgos_system_get_cache().call.bad_reply);
  transport=(orgos_ipc_result_t){1,0};assert(orgos_system_get_cache().call.bad_reply);
  transport.status=-8;assert(orgos_system_get_cache().call.bad_reply);
  force_transport=false;end();
}
static char rendered[32768];static size_t used,output_limit;
static bool failed;static unsigned int calls_at_failure;
static bool output(const char *s,size_t n) {
  assert(!failed);
  if(n>output_limit-used) {failed=true;calls_at_failure=calls;return false;}
  assert(used+n<sizeof(rendered));memcpy(rendered+used,s,n);used+=n;rendered[used]=0;
  return true;
}
typedef console_command_result_t (*handler_t)(const char *,
    console_command_output_t);
static void command(handler_t handler,const char *args,size_t limit) {
  used=0;output_limit=limit;failed=false;memset(rendered,0,sizeof(rendered));
  console_command_result_t r=handler(args,output);
  assert(r==(failed?COMMAND_OUTPUT_ERROR:COMMAND_CONTINUE));
  if(failed)assert(calls==calls_at_failure);
}
static void presentation(void) {
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,5);
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));
  const struct { handler_t handler; const char *args; } commands[] = {
    {console_system_fdt, ""},
    {console_system_fdt, "dma"},
    {console_system_cache, ""},
    {console_system_irq, ""},
    {console_system_process, "list"},
    {console_system_process, "status 0"},
    {console_system_terminal, ""},
    {console_system_terminal, "status"},
    {console_system_kmap, ""},
    {console_system_kmap, "audit"},
    {console_system_kmap, "audit status"},
    {console_system_pci, ""},
    {console_system_pci, "dma"},
    {console_system_pci, "interrupts"},
    {console_system_pci, "msi"},
    {console_system_pci, "msi irq"},
    {console_system_pci, "msi mode"}
  };
  begin(0);
  for(size_t i=0;i<sizeof(commands)/sizeof(commands[0]);i++) {
    command(commands[i].handler,commands[i].args,sizeof(rendered)-1);assert(used && !failed);
    size_t length=used;
    for(size_t limit=0;limit<length;limit+=97) {
      command(commands[i].handler,commands[i].args,limit);assert(failed);
    }
  }
  const struct { handler_t handler; const char *args; } invalid[] = {
    {console_system_irq, "arm x"},
    {console_system_irq, "clear x"},
    {console_system_kmap, "audit start x"},
    {console_system_kmap, "audit stop x"},
    {console_system_process, "status 2 extra"},
    {console_system_process, "status 4294967296"},
    {console_system_process, "reset 0"},
    {console_system_terminal, "console 0"},
    {console_system_pci, "msi mode on extra"},
    {console_system_pci, "dma test"},
    {console_system_fdt, "dma x"},
    {console_system_pci, "interrupts x"},
    {console_system_fdt, "bogus"}
  };
  for(size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);i++) {
    unsigned int before=calls;command(invalid[i].handler,invalid[i].args,sizeof(rendered)-1);
    assert(calls==before);
  }
  bool saved_available=available;available=false;
  command(console_system_pci, "",sizeof(rendered)-1);
  assert(!strstr(rendered,"root vendor:") && !strstr(rendered,"bar0:"));
  assert(strstr(rendered,"unavailable"));
  available=saved_available;
  el0_context_info_t peer=contexts[1];contexts[1]=(el0_context_info_t){0};
  command(console_system_process, "status 1",sizeof(rendered)-1);
  assert(strstr(rendered,"EMPTY (no instance)"));contexts[1]=peer;
  command(console_system_cache, "",sizeof(rendered)-1);
  puts("Native EL0 handler rendering (not AArch64 execution):");puts(rendered);
  end();
}
static void independent(void) {
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(0)));begin(0);
  assert(!orgos_system_get_cache_registers().call.status);
  assert(orgos_system_request_irq(1).call.status==SYSCALL_EACCES);
  assert(orgos_system_set_audit_control(1).call.status==SYSCALL_EACCES);end();
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,5);
  assert(system_irq_authority_grant(test_reference(0)));begin(0);
  assert(orgos_system_get_cache_registers().call.status==SYSCALL_EACCES);
  assert(orgos_system_set_audit_control(1).call.status==SYSCALL_EACCES);end();
  system_authority_revoke(0,5);
  assert(system_audit_authority_grant(test_reference(0)));begin(0);
  assert(orgos_system_get_cache_registers().call.status==SYSCALL_EACCES);
  assert(orgos_system_request_irq(1).call.status==SYSCALL_EACCES);end();
  system_authority_revoke(0,5);
}
static void msi_policy_route(void) {
  assert(claim<0);
  contexts[0].state=EL0_CONTEXT_READY;
  unsigned int count=mode_writes;
  begin(0);
  assert(orgos_system_set_msi_mode(false).call.status==SYSCALL_EACCES);
  end();
  assert(mode_writes==count && system_msi_authority_grant(test_reference(0)));
  begin(0);
  unsigned char q[8]={0},reply[IPC_SYSTEM_SET_MSI_MODE_SIZE];
  memset(reply,0xa5,sizeof(reply));
  ipc_result_t r=ipc_system(0,IPC_SYSTEM_SET_MSI_MODE|(1ULL<<32),q,8,reply,sizeof(reply));
  assert(r.status==SYSCALL_ENOSYS && !r.length && mode_writes==count);
  q[4]=1;r=ipc_system(0,IPC_SYSTEM_SET_MSI_MODE,q,8,reply,sizeof(reply));
  assert(r.status==SYSCALL_EINVAL && !r.length && mode_writes==count);q[4]=0;
  r=ipc_system(0,IPC_SYSTEM_SET_MSI_MODE,q,8,reply,sizeof(reply)-1);
  assert(r.status==SYSCALL_ENOBUFS && !r.length && mode_writes==count);
  end();
  if(available) {
    orgos_system_msi_set_result_t result;
    begin(0);result=orgos_system_set_msi_mode(false);end();
    assert(!result.call.status && result.result==IPC_SYSTEM_AVAILABLE &&
        result.info.outcome==IPC_SYSTEM_MSI_DISABLED_VERIFIED);
    begin(0);result=orgos_system_set_msi_mode(true);end();
    assert(!result.call.status && result.info.outcome==IPC_SYSTEM_MSI_ENABLED);
  }
  system_authority_revoke(0,contexts[0].instance);
}

static void high_slot_observations(void) {
  if (!available) return;
  unsigned int high=PROCESS_CAPACITY-1U;
  el0_context_info_t saved=contexts[high];
  contexts[high]=(el0_context_info_t){.state=EL0_CONTEXT_READY,
      .workload=EL0_WORKLOAD_APPLICATION,.lifetime=EL0_INSTANCE_LIVE,.space_allocated=true,.instance=4096+high};
  uint64_t instance=contexts[high].instance;
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,0,contexts[0].instance);
  assert(application_authority_grant(APPLICATION_GRANT_OBSERVATION,test_reference(high)));
  irq_process_slot=terminal_process_slot=high;irq_process_instance=instance;
  begin(high);
  assert(orgos_system_get_mapping().info.contexts==PROCESS_CAPACITY);
  assert(orgos_system_get_process(high,instance).info.id==high);
  assert(orgos_system_get_process_mapping(high,instance).info.id==high);
  assert(orgos_system_get_process_fault(high,instance).info.id==high);
  assert(orgos_system_get_process_timeout(high,instance).info.id==high);
  assert(orgos_system_get_process_diagnostic(high,instance).info.id==high);
  assert(orgos_system_get_process(high,instance+1).result==IPC_SYSTEM_STALE);
  assert(orgos_system_get_process(PROCESS_CAPACITY,0).call.status==SYSCALL_EINVAL);
  assert(orgos_system_get_terminal_owner().info.context_id==high);
  assert(orgos_system_get_irq_record(1).info.process_slot==high);
  orgos_system_evidence_t q={.kind=IPC_EVIDENCE_FAULT,.index=high,.instance=instance};
  orgos_system_evidence_result_t evidence=orgos_system_get_evidence(q);
  assert(!evidence.call.bad_reply && !evidence.call.status &&
      evidence.info.words[EVIDENCE_SLOT]==high);
  q=(orgos_system_evidence_t){.kind=IPC_EVIDENCE_IRQ,.index=2};
  assert(orgos_system_get_evidence(q).call.status==SYSCALL_EINVAL);
  corrupt=8;corruption=0;
  assert(orgos_system_get_process(high,instance).call.bad_reply);corrupt=-1;
  corrupt=15;corruption=0xff;
  assert(orgos_system_get_process_mapping(high,instance).call.bad_reply);corrupt=-1;
  char args[48];snprintf(args,sizeof(args),"status %u",high);
  command(console_system_process,args,sizeof(rendered)-1);
  assert(strstr(rendered,"Process"));
  command(console_system_process,"list",sizeof(rendered)-1);
  end();
  application_authority_revoke(APPLICATION_GRANT_OBSERVATION,high,instance);
  contexts[high]=saved;irq_process_slot=0;irq_process_instance=5;terminal_process_slot=1;
}

static void supervisor_protocol(void);
static void evidence_protocol(void);
static void structured_protocol(void);
int main(int argc,char **argv) {
  fixture_console=fixture_application;fixture_console.name="console";
  fixture_console.selector=APPLICATION_CONSOLE;fixture_console.image.identity.bytes[0]=0x88;
  if(argc>1 && !strcmp(argv[1],"unavailable"))available=false;
  if(argc>1 && !strcmp(argv[1],"unsupported"))dma.dma_cell_count=6;
  if(argc>1 && !strcmp(argv[1],"invalid-dma"))dma.dma_cell_count=33;
  if(argc>1 && !strcmp(argv[1],"maximum")) {
    dma.dma_cell_count=32;dma.scb_cell_count=8;
    for(unsigned int i=0;i<32;i++)dma.dma_cells[i]=0x1000+i;
    for(unsigned int i=0;i<8;i++)dma.scb_cells[i]=0x2000+i;
  }
  system_information_init();
  if(argc==1) {
    trusted_print=true;
    system_ipc_diagnostic_test();
    trusted_print=false;
  }
  contexts[0]=(el0_context_info_t){.state=EL0_CONTEXT_READY,.instance=5,
    .workload=EL0_WORKLOAD_APPLICATION,.lifetime=EL0_INSTANCE_LIVE,.space_allocated=true};
  contexts[1]=(el0_context_info_t){.state=EL0_CONTEXT_READY,.instance=6,
    .workload=EL0_WORKLOAD_APPLICATION,.lifetime=EL0_INSTANCE_LIVE,
    .space_allocated=true,.reclamation=INSTANCE_RECLAIM_PENDING};
  system_information_init();system_information_init();assert(parses==1);
  independent();grants();wire_shapes();
  if(argc>1 && !strcmp(argv[1],"unsupported")) {
    begin(0);assert(!orgos_system_get_fdt_dma().info.decoded);
    assert(orgos_system_get_fdt_dma_decoded().result==1);
    assert(orgos_system_get_fdt_dma_cell(6).result==2);end();
  } else if(argc>1 && !strcmp(argv[1],"maximum")) {
    begin(0);assert(!orgos_system_get_fdt_dma().info.decoded);
    assert(orgos_system_get_fdt_dma_cell(40).result==IPC_SYSTEM_END);
    assert(orgos_system_get_fdt_dma_cell(39).info.kind==1);
    assert(orgos_system_get_fdt_dma_cell(39).info.value==0x2007);
    assert(orgos_system_get_fdt_dma_cell(41).call.status==SYSCALL_EINVAL);end();
  } else if(argc>1 && !strcmp(argv[1],"invalid-dma")) {
    begin(0);assert(orgos_system_get_fdt_dma().result==IPC_SYSTEM_UNAVAILABLE);
    assert(orgos_system_get_fdt_info().result==IPC_SYSTEM_AVAILABLE);
    assert(orgos_system_get_fdt_dma_cell(40).result==IPC_SYSTEM_UNAVAILABLE);end();
  } else focused();
  client_shapes();controls();presentation();msi_policy_route();
  if (argc==1) {supervisor_protocol();evidence_protocol();structured_protocol();}
  high_slot_observations();
  assert(parses==1);
  printf("System information: protocol/client/grants/deferred/profiling/commands PASS\n");
  return 0;
}

#include "supervisor_protocol_test.inc"

#include "execution_evidence_protocol_test.inc"

void el0_context_reclaim_step(void) { }

#include "structured_observation_test.inc"
