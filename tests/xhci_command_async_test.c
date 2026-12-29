// Real controller command transport/dispatcher; provisioned DMA and MMIO modeled.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/xhci.c"

static _Alignas(PAGE_SIZE) xhci_trb_t commands[XHCI_RING_TRBS], events[XHCI_RING_TRBS];
static uint32_t registers[2048];
static uint64_t now, time_step;
static unsigned int time_reads, doorbells, control_passes, barriers;
static bool fail_clean, fail_invalidate, fail_link, automatic;

void *kernel_device_pointer(paddr_t address,size_t bytes) {
  assert(address>=XHCI_BASE && address-XHCI_BASE<sizeof(registers) && bytes==4);
  unsigned int offset=(unsigned int)(address-XHCI_BASE);
  assert(!(offset&3));
  if (offset==0x1000) {
    assert(command_operation.reference.id && controller_state.command_outstanding &&
        command_operation.waiter && command_operation.waiter->active);
    doorbells++;
  }
  return &registers[offset/4];
}
void xhci_io_barrier(void) { barriers++; }
uint64_t timer_now_us(void) { uint64_t value=now;now+=time_step;time_reads++;return value; }
void timer_delay_ms(uint32_t ms) { (void)ms;assert(!"Command engine must not delay"); }
bool pcie_xhci_ready(void) { return true; }
bool pcie_xhci_bar_valid(void) { return true; }
bool pcie_xhci_get_command(uint16_t *command) { *command=PCI_CMD_BUS_MASTER;return true; }
bool cache_get_info(cache_info_t *info) {
  *info=(cache_info_t){.data_line_size=64,.instruction_line_size=64};return true;
}
bool cache_clean(const void *pointer,size_t size) {
  assert(pointer && size);
  uintptr_t last=(uintptr_t)&commands[XHCI_RING_TRBS-1U]&~(uintptr_t)63;
  return !fail_clean && !(fail_link && (uintptr_t)pointer==last);
}
static void event(uint8_t code) {
  assert(command_operation.waiter && command_operation.waiter->active);
  events[event_index]=(xhci_trb_t){.parameter=command_operation.waiter->trb_address,
      .status=(uint32_t)code<<24,.control=(XHCI_TRB_COMMAND_EVENT<<10)|
        (2U<<24)|(event_cycle ? XHCI_TRB_CYCLE:0)};
}
bool cache_invalidate(const void *pointer,size_t size) {
  assert(pointer && size);
  if (fail_invalidate) return false;
  if (automatic && command_operation.waiter &&
      !command_operation.waiter->completed) event(XHCI_COMPLETION_SUCCESS);
  return true;
}
uint32_t irq_pcie_msi_hardware_count(void) { return 0; }
uint64_t irq_pcie_msi_last_time_us(void) { return 0; }
unsigned int xhci_bulk_in_service_completed(void) { return 0; }
void xhci_control_service(void) { control_passes++; }
xhci_device_t *xhci_device_by_slot(uint8_t slot) { (void)slot;return NULL; }
xhci_route_target_t xhci_completion_target(xhci_device_t *device) {
  (void)device;return (xhci_route_target_t){0};
}
xhci_event_waiter_t *xhci_waiter_register(uint8_t type,uint8_t slot,
    uint8_t endpoint,uint64_t trb) {
  return xhci_completion_register(type,slot,endpoint,trb);
}
static void fresh(void) {
  // Reset a modeled independent controller; never a live recovery procedure.
  for (unsigned int i=0;i<XHCI_EVENT_WAITERS;i++)
    xhci_waiter_release((xhci_event_waiter_t *)xhci_completion_at(i));
  memset(&command_operation,0,sizeof(command_operation));
  memset(commands,0,sizeof(commands));memset(events,0,sizeof(events));
  memset(registers,0,sizeof(registers));
  controller_state=(xhci_controller_status_t){.running=true,.verified=true};
  controller_dma=(xhci_dma_t){
    .command_ring={.virtual=commands,.bus=0x100000000ULL,.pages=1,.owner=DMA_OWNER_DEVICE},
    .event_ring={.virtual=events,.bus=0x100001000ULL,.pages=1,.owner=DMA_OWNER_DEVICE}};
  commands[255].control=(6U<<10)|XHCI_TRB_CYCLE|XHCI_TRB_TOGGLE_CYCLE;
  registers[XHCI_CAPLENGTH_HCIVERSION/4]=(0x100U<<16)|0x20;
  registers[XHCI_HCSPARAMS1/4]=(1U<<24)|(1U<<8)|8U;
  registers[XHCI_DBOFF/4]=0x1000;registers[XHCI_RTSOFF/4]=0x800;
  registers[(0x20+XHCI_USBCMD)/4]=XHCI_CMD_RUN;
  command_index=event_index=completed_commands=0;command_cycle=event_cycle=1;
  event_stats=(xhci_event_stats_t){0};
  now=time_step=0;time_reads=doorbells=control_passes=barriers=0;
  fail_clean=fail_invalidate=fail_link=automatic=false;
}
static xhci_command_ref_t begin(void) {
  xhci_trb_t command={.parameter=0x1234,.control=XHCI_TRB_NOOP_CMD<<10};
  xhci_command_completion_t initial;
  xhci_command_ref_t reference;
  unsigned int reads=time_reads;
  assert(xhci_command_start(&command,&reference,&initial)==XHCI_COMMAND_OK);
  assert(reference.id && initial.command_address==controller_dma.command_ring.bus+
      (uint64_t)command_index*sizeof(xhci_trb_t));
  assert(time_reads-reads==1); // Submission cannot wait for any completion.
  memset(&command,0xa5,sizeof(command));memset(&initial,0xa5,sizeof(initial));
  assert(commands[command_index].parameter==0x1234);
  return reference;
}
int main(void) {
  xhci_command_async_info_t info;
  xhci_command_completion_t initial;
  xhci_command_ref_t denied;
  const xhci_trb_t noop={.control=XHCI_TRB_NOOP_CMD<<10};
  fresh();xhci_command_ref_t reference=begin();
  for (unsigned int i=0;i<10;i++) {
    unsigned int reads=time_reads;
    assert(xhci_command_poll(reference,&info) && info.state==XHCI_COMMAND_PENDING);
    assert(time_reads-reads==1 && !event_index && doorbells==1);
  }
  assert(!xhci_command_reap(reference,&info));
  assert(xhci_command_start(&noop,&denied,&initial)==XHCI_COMMAND_BUSY && !denied.id);
  event(1);assert(xhci_service(1)==XHCI_SERVICE_PROGRESS && control_passes==1);
  assert(xhci_command_poll(reference,&info) && info.state==XHCI_COMMAND_COMPLETE &&
      info.result==XHCI_COMMAND_OK && info.completion.slot_id==2);
  assert(xhci_command_start(&noop,&denied,&initial)==XHCI_COMMAND_BUSY);
  assert(xhci_command_reap(reference,&info));
  assert(!xhci_command_poll(reference,&info) && info.state==XHCI_COMMAND_IDLE);

  // Real command/event rings both wrap without borrowing caller storage.
  fresh();uint64_t previous=reference.id;
  for (unsigned int i=0;i<300;i++) {
    reference=begin();assert(reference.id>previous);previous=reference.id;
    assert(!xhci_command_poll((xhci_command_ref_t){reference.id-1},&info));
    event(1);assert(xhci_service(1)==XHCI_SERVICE_PROGRESS);
    assert(xhci_command_reap(reference,&info) && info.completion.command_number==i+1);
  }
  assert(command_index==45 && !command_cycle && event_index==44 && !event_cycle &&
      !(commands[255].control&XHCI_TRB_CYCLE) && doorbells==300);

  fresh();reference=begin();now=XHCI_COMMAND_TIMEOUT_US;
  assert(xhci_service(8)==XHCI_SERVICE_IDLE && control_passes==1);
  assert(xhci_command_poll(reference,&info) && info.state==XHCI_COMMAND_UNCERTAIN &&
      command_operation.waiter->active && !event_index);
  fresh();now=UINT64_MAX-100;reference=begin();now=999899;
  assert(xhci_command_poll(reference,&info) && info.state==XHCI_COMMAND_UNCERTAIN &&
      info.completion.elapsed_us==XHCI_COMMAND_TIMEOUT_US);

  // Timeout retains the exact waiter/ring; late success and error never retry.
  for (unsigned int code=1;code<=6;code+=5) {
    fresh();reference=begin();xhci_event_waiter_t *waiter=command_operation.waiter;
    now=XHCI_COMMAND_TIMEOUT_US;
    assert(xhci_command_poll(reference,&info) && info.state==XHCI_COMMAND_UNCERTAIN &&
        info.result==XHCI_COMMAND_TIMEOUT && waiter->active && !command_index);
    assert(!xhci_command_reap(reference,&info));
    event((uint8_t)code);assert(xhci_service(1)==XHCI_SERVICE_PROGRESS);
    assert(xhci_command_poll(reference,&info) &&
        info.state==XHCI_COMMAND_TERMINAL_FAILED && info.result==XHCI_COMMAND_TIMEOUT &&
        info.completion.completion_code==code && !waiter->active && !command_index);
    assert(controller_state.command_ring_failed && !controller_state.command_outstanding);
    assert(xhci_command_reap(reference,&info));
    assert(xhci_command_start(&noop,&denied,&initial)==XHCI_COMMAND_BUSY && doorbells==1);
  }
  fresh();reference=begin();event(6);assert(xhci_service(1)==XHCI_SERVICE_PROGRESS);
  assert(xhci_command_reap(reference,&info) && info.result==XHCI_COMMAND_FAILED &&
      controller_state.command_ring_failed && !command_index);
  fresh();reference=begin();fail_invalidate=true;
  assert(xhci_service(1)==XHCI_SERVICE_FAILED);
  assert(xhci_command_poll(reference,&info) && info.state==XHCI_COMMAND_UNCERTAIN &&
      info.result==XHCI_COMMAND_CACHE_ERROR && command_operation.waiter->active);
  fresh();reference=begin();registers[(0x20+XHCI_USBSTS)/4]=XHCI_STS_HALTED;
  assert(xhci_command_poll(reference,&info) && info.state==XHCI_COMMAND_UNCERTAIN);
  fresh();command_cycle=0;completed_commands=255;reference=begin();fail_link=true;
  event(1);assert(xhci_service(1)==XHCI_SERVICE_PROGRESS);
  assert(xhci_command_reap(reference,&info) && info.result==XHCI_COMMAND_CACHE_ERROR &&
      !command_index && controller_state.command_ring_failed);
  fresh();fail_clean=true;
  assert(xhci_command_start(&noop,&denied,&initial)==XHCI_COMMAND_CACHE_ERROR &&
      !denied.id && !doorbells && !controller_state.command_outstanding);
  // The current blocking adapter drives the same persistent engine.
  fresh();automatic=true;
  assert(xhci_command_submit(&noop,&initial)==XHCI_COMMAND_OK &&
      initial.command_number==1 && !command_operation.reference.id);
  fresh();last_command_operation=UINT64_MAX;
  assert(xhci_command_start(&noop,&denied,&initial)==XHCI_COMMAND_UNAVAILABLE &&
      !denied.id && !doorbells);
  puts("xHCI commands: exact persistent references, bounded polling, real dispatch/wrap, retained timeout/late owners and failures PASS");
}
