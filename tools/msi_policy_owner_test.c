// Production MSI owner with fixed register/event edges; no real MMIO claim.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/usb.c"

static unsigned int calls, service_calls, fault;
static bool pci_enabled, xhci_enabled, gic_enabled;
static unsigned int trace[400], used;
static void record(unsigned int n) { assert(used<400);trace[used++]=n;calls++; }
uint64_t timer_now_us(void) { return 123; }
uint32_t irq_pcie_msi_hardware_count(void) { return 7; }
pcie_msi_prepare_result_t pcie_msi_host_prepare(void) {
  record(1);return fault==10?PCIE_MSI_PREPARE_NOT_READY:PCIE_MSI_PREPARE_OK;
}
bool gic_prepare_pcie_msi(void) { record(2);return fault!=11; }
bool pcie_xhci_msi_program(void) { record(3);return fault!=12; }
bool pcie_xhci_msi_set_enabled(bool on) {
  record(on?4:10);
  if(on && fault==13)return false;
  if(!on && fault==20)return false;
  pci_enabled=on;return true;
}
bool xhci_msi_test_set_enabled(bool on) {
  record(on?5:9);
  if(on && fault==14)return false;
  if(!on && fault==20)return false;
  xhci_enabled=on;return true;
}
xhci_service_result_t xhci_service(unsigned int budget) {
  assert(budget==8);record(6);service_calls++;
  if(fault==16)return XHCI_SERVICE_FAILED;
  if(fault==19)return XHCI_SERVICE_PROGRESS;
  return XHCI_SERVICE_IDLE;
}
bool pcie_msi_host_probe(pcie_msi_host_info_t *info) {
  record(7);*info=(pcie_msi_host_info_t){0};
  if(fault==17)info->interrupt_status=2;
  if(fault==18)info->interrupt_status=1;
  return fault!=15;
}
uint32_t pcie_msi_host_irq_quiesce(void) { record(12);return fault==18?0:1; }
bool pcie_msi_host_unmask_vector0(void) { record(8);return true; }
void gic_enable_irq(uint32_t id) { assert(id==GIC_IRQ_PCIE_MSI);record(13);gic_enabled=true; }
void gic_pcie_msi_test_finish(void) { record(11);gic_enabled=false; }
bool gic_get_pcie_msi_info(gic_pcie_msi_info_t *info) {
  record(14);*info=(gic_pcie_msi_info_t){.enabled=gic_enabled};return true;
}
bool pcie_xhci_get_interrupt_info(pcie_xhci_interrupt_info_t *info) {
  record(15);*info=(pcie_xhci_interrupt_info_t){.msi_enabled=pci_enabled};return true;
}
static void fresh(void) {
  usb_initialised=true;usb_service_failed=false;
  hub_changes=(usb_hub_change_state_t){0};
  msi_mode=(usb_msi_mode_info_t){0};
  calls=service_calls=fault=used=0;
  pci_enabled=xhci_enabled=gic_enabled=false;
}
int main(void) {
  // Actual USB setter must preserve requests/epochs and continuing ownership.
  auto_enum_scheduler=(usb_auto_enum_scheduler_t){
    .status={.enabled=true,.attempts=9},.next_check_us=123,
    .pending_ports=6,.next_port=3,.port_epoch={0,4,5,6,7}};
  usb_auto_enum_scheduler_t saved=auto_enum_scheduler;
  usb_auto_enum_set_enabled(false);saved.status.enabled=false;
  assert(!memcmp(&saved,&auto_enum_scheduler,sizeof(saved)) && !calls);
  usb_auto_enum_set_enabled(true);
  saved.status.enabled=true;saved.status.pending=true;saved.next_check_us=0;
  assert(!memcmp(&saved,&auto_enum_scheduler,sizeof(saved)) && !calls);
  usb_auto_enum_set_enabled(true);
  assert(!memcmp(&saved,&auto_enum_scheduler,sizeof(saved)) && !calls);
  fresh();
  assert(usb_msi_mode_set(true));
  assert(msi_mode.enabled && pci_enabled && xhci_enabled && gic_enabled);
  unsigned int expected[]={1,2,3,4,5,6,7,8,13};
  assert(used==9 && !memcmp(trace,expected,sizeof(expected)));
  unsigned int before=calls;
  assert(!usb_msi_mode_set(true) && calls==before); // Repeated enable rejects.
  used=0;
  assert(usb_msi_mode_set(false));
  unsigned int disabled[]={9,10,11,12,14,15,7};
  assert(used==7 && !memcmp(trace,disabled,sizeof(disabled)));
  assert(!msi_mode.enabled && !pci_enabled && !xhci_enabled && !gic_enabled);
  before=calls;assert(usb_msi_mode_set(false) && calls==before);
  for(unsigned int stage=10;stage<=19;stage++) {
    fresh();fault=stage;
    assert(!usb_msi_mode_set(true));
    assert(!msi_mode.enabled && msi_mode.faulted && msi_mode.failures==1);
    assert(msi_mode.fault_stage==stage);
    assert(service_calls<=32);
    if(stage==19)assert(service_calls==32); // Real handshake exhaustion.
  }
  fresh();assert(usb_msi_mode_set(true));
  usb_change_fail(3);
  usb_service_fault(USB_LIFECYCLE_FAULT_HUB);
  assert(!usb_service_available() && !usb_service_failed &&
      !msi_mode.enabled && msi_mode.faulted && msi_mode.failures==1 &&
      !pci_enabled && !xhci_enabled && !gic_enabled);
  before=calls;
  usb_service_fault(USB_LIFECYCLE_FAULT_HUB);
  assert(calls==before && msi_mode.failures==1);
  fresh();assert(usb_msi_mode_set(true));fault=20;
  assert(!usb_msi_mode_set(false));
  assert(msi_mode.disarm_failed && msi_mode.faulted && !usb_service_available());
  before=calls;
  assert(usb_msi_mode_set(false) && calls==before && msi_mode.disarm_failed);
  assert(!usb_msi_mode_set(true) && calls==before); // USB service stopped.
  // The IPC must preserve this uncertainty despite the already-disabled no-op result.
  puts("MSI owner: ordering/repetition/fault stages/bounded drain/disarm uncertainty PASS");
}
