// Real IRQ dispatcher/getters; acknowledge, device and timer edges modeled.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "irq.h"
#include "gic.h"
#include "pcie.h"
#include "execution_watchdog.h"

static uint32_t source, pending, eoi_token;
static unsigned int acknowledged, ended, quiesced, finished, uart, watchdog;
uint32_t gic_acknowledge(void) {acknowledged++;return source;}
void gic_end_irq(uint32_t token) {ended++;eoi_token=token;}
uint32_t pcie_msi_host_irq_quiesce(void) {quiesced++;return pending;}
void gic_pcie_msi_test_finish(void) {finished++;}
void uart_handle_irq(void) {uart++;}
void execution_watchdog_irq(const exception_frame_t *frame) {
  assert(frame->elr==0x800010000);watchdog++;
}
uint64_t timer_now_us(void) {return 1234;}
__attribute__((noreturn)) void irq_unexpected(uint32_t id,uint32_t token) {
  (void)id;(void)token;abort();
}
int main(void) {
  exception_frame_t f={.elr=0x800010000,.spsr=0x200,.x={0xabcdef}},before=f;
  assert(!irq_pcie_msi_last_valid());
  source=1023;assert(irq_dispatch_observed(&f)==1023 && !irq_count() && !ended);
  source=GIC_IRQ_PCIE_MSI;pending=0;
  assert(irq_dispatch_observed(&f)==180 && !irq_pcie_msi_last_valid());
  assert(irq_pcie_msi_count()==1 && !irq_pcie_msi_hardware_count());
  source=GIC_IRQ_UART0;assert(irq_dispatch_observed(&f)==153 && uart==1);
  source=GIC_IRQ_EXECUTION_TIMER;
  assert(irq_dispatch_observed(&f)==30 && watchdog==1);
  source=GIC_IRQ_PCIE_MSI;pending=0x10001;
  assert(irq_dispatch_observed(&f)==180 && irq_pcie_msi_last_valid());
  assert(irq_pcie_msi_last_status()==0x10001 && irq_pcie_msi_last_time_us()==1234);
  assert(irq_pcie_msi_hardware_count()==1 && irq_pcie_msi_count()==2);
  pending=0;irq_dispatch(&f);
  assert(irq_pcie_msi_last_valid() && irq_pcie_msi_last_status()==0x10001);
  assert(irq_pcie_msi_count()==3 && irq_pcie_msi_hardware_count()==1);
  assert(acknowledged==6 && ended==5 && eoi_token==180);
  assert(quiesced==3 && finished==3 && irq_count()==5);
  assert(!memcmp(&f,&before,sizeof(f)));
  puts("IRQ observations: delivery/acknowledgement/retention/frame PASS");
}
