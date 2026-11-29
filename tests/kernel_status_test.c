#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "kernel_status.h"
#include "kernel_address.h"
#include "el0_layout.h"
#include "gic.h"

// Native numerical linker symbols. They are never dereferenced by the
// host; observations and AT results are explicitly simulated below.
__asm__(".global __text_start,__text_end,__stack_bottom,__stack_top\n"
        ".set __text_start,0xffffff8000090000\n"
        ".set __text_end,0xffffff8000100000\n"
        ".set __stack_bottom,0xffffff8000180000\n"
        ".set __stack_top,0xffffff8000184000\n"
        ".global exception_vectors,exception_sync_observed\n"
        ".set exception_vectors,0xffffff8000090800\n"
        ".set exception_sync_observed,0xffffff8000091100\n"
        ".global exception_irq_el1_observed,exception_irq_el0_observed\n"
        ".set exception_irq_el1_observed,0xffffff8000091200\n"
        ".set exception_irq_el0_observed,0xffffff8000091300\n"
        ".global __el0_text_start,__el0_text_end\n"
        ".set __el0_text_start,0x100000\n"
        ".set __el0_text_end,0x101000\n");
extern char exception_vectors[], exception_sync_observed[];
extern char exception_irq_el1_observed[], exception_irq_el0_observed[];
static mmu_info_t hardware = {.ttbr0=0x120000,.ttbr1=0x121000,
  .tcr=MMU_TCR_DUAL_4K,.mair=MMU_MAIR_DEVICE_NC_WB,.sctlr=0x81005};
static mmu_address_space_t high = {.root_physical=0x121000};
static mmu_address_space_t idle = {.root_physical=0x120000};
static mmu_address_space_t user[2] = {
  {.root_physical=0x122000},{.root_physical=0x123000}};
static uint64_t flags=0x340, count;
static uint32_t source=GIC_IRQ_UART0;
static bool regime=true, bad_translation, change_frame, change_root;
static uint64_t observed_pc=KERNEL_BASE+0x95000;
static uint64_t observed_sp=KERNEL_BASE+0x183000;
static unsigned int dispatches, observations;
static jmp_buf panic;
uint64_t kernel_irq_lock(void) {
  uint64_t previous=flags; flags=0x3c0; return previous;
}
void kernel_irq_unlock(uint64_t previous) { flags=previous; }
uint64_t kernel_read_vbar(void) { return (uintptr_t)exception_vectors; }
void kernel_observe(kernel_observation_t *o) {
  o->pc=observed_pc+4*observations;
  o->sp=observed_sp-16*observations++;
}
bool mmu_kernel_valid(void) { return regime; }
void mmu_get_info(mmu_info_t *i) { *i=hardware; }
const mmu_address_space_t *mmu_high_address_space(void) { return &high; }
const mmu_address_space_t *mmu_kernel_address_space(void) { return &idle; }
const mmu_address_space_t *mmu_context_address_space(unsigned int id) {
  return id<2 ? &user[id] : NULL;
}
bool mmu_space_inspect(const mmu_address_space_t *s, uint64_t va,
                       mmu_descriptor_info_t *i) {
  assert(s==&user[0] || s==&user[1]);
  *i=(mmu_descriptor_info_t){.access_permissions=3,.physical_address=va};
  return true;
}
bool mmu_translate(uint64_t va, mmu_translation_t *t) {
  paddr_t pa;
  if (!kernel_physical_address(va,1,&pa)) return false;
  *t=(mmu_translation_t){.physical_address=pa+(bad_translation ? 4096 : 0)};
  return true;
}
bool mmu_translate_write(uint64_t va, mmu_translation_t *t) {
  return mmu_translate(va,t);
}
uint64_t irq_count(void) { return count; }
uint32_t irq_dispatch_observed(exception_frame_t *frame) {
  if (source!=1023) count++;
  if (change_frame) frame->x[30]^=1;
  if (change_root) hardware.ttbr1^=4096;
  return source;
}
void irq_dispatch(exception_frame_t *frame) {
  (void)irq_dispatch_observed(frame);
}
void exception_dispatch(exception_frame_t *frame) {
  assert(frame->elr>=KERNEL_BASE); frame->elr+=4; dispatches++;
}
__attribute__((noreturn)) void exception_panic(uint64_t vector,
    uint64_t esr,uint64_t elr,uint64_t far,uint64_t spsr) {
  (void)vector; (void)esr; (void)elr; (void)far; (void)spsr;
  longjmp(panic,1);
}
#include "../src/kernel_status.c"
#include "../src/kernel_probe.c"

static char output[16384];
static size_t used;
void console_putc(char c) { assert(used+1<sizeof(output)); output[used++]=c; }
void console_puts(const char *s) { while (*s) console_putc(*s++); }
void console_puthex64(uint64_t n) {
  char b[17]; snprintf(b,sizeof(b),"%016llX",(unsigned long long)n);
  console_puts(b);
}
void console_printf(const char *fmt,...) {
  va_list args; va_start(args,fmt);
  char b[1024]; vsnprintf(b,sizeof(b),fmt,args); va_end(args);
  console_puts(b);
}
static unsigned int svc_calls;
static uint64_t svc_failures;
uint64_t exception_test(void) {
  svc_calls++;
  exception_frame_t f={.vector=4,.esr=0x56000021,.spsr=5,
    .elr=KERNEL_BASE+0x95000,.sp=KERNEL_BASE+0x183000};
  exception_sync_entry(&f,(uintptr_t)exception_sync_observed);
  return svc_failures;
}
uint32_t uart_rx_overruns(void) { return 0; }
#include "../src/console_mmu.c"
static void command(const char *s,const char *expected) {
  memset(output,0,sizeof(output)); used=0;
  cmd_kmap(s); assert(strstr(output,expected));
}
static exception_frame_t frame(bool lower) {
  exception_frame_t f={.vector=lower ? 9 : 5,
    .elr=lower ? 0x100100 : KERNEL_BASE+0x96000,
    .sp=lower ? EL0_STACK_TOP-256 : KERNEL_BASE+0x183000,
    .sp_el0=EL0_STACK_TOP-256,.spsr=lower ? 0 : 5};
  for (unsigned int i=0;i<31;i++) f.x[i]=KERNEL_BASE+0x97000+i;
  return f;
}
int main(void) {
  exception_frame_t f=frame(false), original=f;
  f.esr=0x56000021; original=f;
  exception_sync_entry(&f,(uintptr_t)exception_sync_observed);
  assert(dispatches==1 && f.elr==original.elr+4);
  assert(f.x[30]==original.x[30] && flags==0x340);
  if (!setjmp(panic)) { exception_sync_entry(&f,0x91100); assert(false); }
  kernel_observation_t v,h;
  assert(kernel_sync_read(&v,&h) && v.pc==(uintptr_t)exception_sync_observed);
  assert(h.pc>=KERNEL_BASE && h.sp>=KERNEL_BASE);
  kernel_irq_record_t r[2];
  kernel_irq_arm(); source=1023; f=frame(false);
  exception_irq_entry(&f,(uintptr_t)exception_irq_el1_observed);
  assert(kernel_irq_read(r) && !r[0].observed);
  source=GIC_IRQ_UART0;
  for (unsigned int p=0;p<2;p++) {
    hardware.ttbr0=p ? user[1].root_physical : idle.root_physical;
    f=frame(p); original=f;
    exception_irq_entry(&f,(uintptr_t)(p ? exception_irq_el0_observed :
                                         exception_irq_el1_observed));
    assert(!memcmp(&f,&original,sizeof(f)));
  }
  hardware.ttbr0=idle.root_physical;
  assert(kernel_irq_read(r) && r[0].verified && r[1].verified);
  assert(r[0].interrupted_pa==0x96000);
  bad_translation=true;
  assert(kernel_irq_read(r) && !r[0].verified && !r[1].verified);
  bad_translation=false;
  // A valid user PC is insufficient if its interrupted SP is not owned.
  kernel_irq_arm(); hardware.ttbr0=user[0].root_physical;
  f=frame(true); f.sp=f.sp_el0=EL0_STACK_VA-16;
  exception_irq_entry(&f,(uintptr_t)exception_irq_el0_observed);
  hardware.ttbr0=idle.root_physical;
  assert(kernel_irq_read(r) && !r[1].verified);
  kernel_irq_arm(); f=frame(false); change_frame=true;
  if (!setjmp(panic)) {
    exception_irq_entry(&f,(uintptr_t)exception_irq_el1_observed);
    assert(false);
  }
  change_frame=false; change_root=true; kernel_irq_arm(); f=frame(false);
  if (!setjmp(panic)) {
    exception_irq_entry(&f,(uintptr_t)exception_irq_el1_observed);
    assert(false);
  }
  change_root=false; hardware.ttbr1=0x121000;
  kernel_irq_arm(); f=frame(false);
  if (!setjmp(panic)) { exception_irq_entry(&f,0x91200); assert(false); }
  kernel_observation_t o[3]; uint64_t result;
  assert(kernel_execution_probe(o,&result) && result==42);
  bad_translation=true; assert(!kernel_execution_probe(o,&result));
  bad_translation=false; regime=false;
  assert(!kernel_execution_probe(o,&result));
  assert(!kernel_irq_read(r)); regime=true;
  assert(!kernel_execution_probe(NULL,&result));
  command("", "Higher-half kernel: ACTIVE / VERIFIED");
  command("test", "High kernel execution/stack test: PASS");
  assert(strstr(output,"Calculation result: 42 (expected 42)"));
  const char *retired[] = {"runtime", "code test", "fixed test", "stack",
    "stack test", "vectors", "vectors test", "vectors irq arm"};
  for (unsigned int i=0;i<sizeof(retired)/sizeof(retired[0]);i++) {
    unsigned int before=observations;
    command(retired[i], "Usage: kmap [test]");
    assert(observations==before && svc_calls==0);
  }
  hardware.ttbr0=user[0].root_physical;
  command("", "Higher-half kernel: INVALID");
  hardware.ttbr0=idle.root_physical;
  memset(output,0,sizeof(output)); used=0;
  cmd_svc("");
  assert(svc_calls==1 && strstr(output,"EL1 SVC context test: PASS"));
  assert(strstr(output,"High vector/handler: VERIFIED"));
  assert(strstr(output,"Observed handler SP"));
  svc_failures=1;
  memset(output,0,sizeof(output)); used=0;
  cmd_svc(""); assert(strstr(output,"EL1 SVC context test: FAIL"));
  assert(strstr(output,"Context mismatch mask: 0x0000000000000001"));
  svc_failures=0; bad_translation=true;
  used=0; memset(output,0,sizeof(output));
  cmd_svc(""); assert(svc_calls==3 && strstr(output,"context test: FAIL"));
  assert(strstr(output,"High vector/handler: NOT VERIFIED"));
  assert(!strstr(output,"Observed high C handler"));
  bad_translation=false;
  used=0; memset(output,0,sizeof(output));
  cmd_svc("extra"); assert(svc_calls==3 && strstr(output,"Usage: svc"));
  used=0; memset(output,0,sizeof(output));
  cmd_irq("arm"); assert(strstr(output,"IRQ observation ARMED"));
  used=0; memset(output,0,sizeof(output));
  cmd_irq(""); assert(strstr(output,"Interrupts handled:"));
  assert(strstr(output,"NOT OBSERVED"));
  assert(strstr(output,"UART RX overruns : 0"));
  regime=false;
  used=0; memset(output,0,sizeof(output));
  cmd_irq("arm"); assert(strstr(output,"IRQ observation refused"));
  regime=true; hardware.ttbr0=user[0].root_physical;
  used=0; memset(output,0,sizeof(output));
  cmd_irq("arm"); assert(strstr(output,"IRQ observation refused"));
  hardware.ttbr0=idle.root_physical;
  used=0; memset(output,0,sizeof(output));
  cmd_irq("arm extra"); assert(strstr(output,"Usage: irq [arm]"));
  assert(flags==0x340);
  puts("High handlers, IRQ rejection, C probe and console dispatch: PASS");
}
