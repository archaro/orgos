#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "gic.h"
#include "irq.h"
#include "kernel_address.h"

static uint32_t iar, pending, eoi_token, unexpected_id, unexpected_token;
static char operations[16];
static unsigned int used;
static jmp_buf fatal;

static void operation(char code) {
  assert(used+1 < sizeof(operations));
  operations[used++] = code;
  operations[used] = '\0';
}
uint32_t gic_acknowledge(void) { operation('A'); return iar; }
void uart_handle_irq(void) { operation('U'); }
uint32_t pcie_msi_host_irq_quiesce(void) { operation('Q'); return pending; }
uint64_t timer_now_us(void) { operation('T'); return 1234; }
void gic_pcie_msi_test_finish(void) { operation('D'); }
void gic_end_irq(uint32_t token) { operation('E'); eoi_token = token; }
__attribute__((noreturn)) void irq_unexpected(uint32_t id, uint32_t token) {
  operation('F'); unexpected_id = id; unexpected_token = token;
  longjmp(fatal, 1);
}

static void prepare(uint32_t token) {
  iar = token;
  eoi_token = UINT32_MAX;
  used = 0;
  operations[0] = '\0';
}

int main(void) {
  exception_frame_t frame = {.vector = 5, .spsr = 5,
    .elr = KERNEL_BASE+0x90000, .sp = KERNEL_BASE+0x183000};
  for (unsigned int i = 0; i < 31; i++) frame.x[i] = UINT64_MAX-i;
  exception_frame_t original = frame;
  assert(irq_count() == 0 && irq_pcie_msi_count() == 0);
  assert(irq_pcie_msi_hardware_count() == 0);

  // A spurious token never dispatches, increments counters or emits EOI.
  prepare(1023U | 0x1000U);
  assert(irq_dispatch_observed(&frame) == 1023);
  assert(!strcmp(operations, "A") && eoi_token == UINT32_MAX);
  assert(irq_count() == 0);

  // Decode the ID, but preserve every other IAR bit when completing it.
  prepare(GIC_IRQ_UART0 | 0x1000U);
  assert(irq_dispatch_observed(&frame) == GIC_IRQ_UART0);
  assert(!strcmp(operations, "AUE") && eoi_token == iar);
  assert(irq_count() == 1 && !memcmp(&frame, &original, sizeof(frame)));

  // A software-pending MSI has no hardware receiver bits to timestamp.
  pending = 0;
  prepare(GIC_IRQ_PCIE_MSI);
  assert(irq_dispatch_observed(&frame) == GIC_IRQ_PCIE_MSI);
  assert(!strcmp(operations, "AQDE") && eoi_token == iar);
  assert(irq_count() == 2 && irq_pcie_msi_count() == 1);
  assert(irq_pcie_msi_hardware_count() == 0);
  assert(irq_pcie_msi_last_status() == 0 && irq_pcie_msi_last_time_us() == 0);

  // Quiesce and disable the receiver before EOI; publish the actual bits.
  pending = 0x80000001;
  prepare(GIC_IRQ_PCIE_MSI | 0x2000U);
  assert(irq_dispatch_observed(&frame) == GIC_IRQ_PCIE_MSI);
  assert(!strcmp(operations, "AQTDE") && eoi_token == iar);
  assert(irq_count() == 3 && irq_pcie_msi_count() == 2);
  assert(irq_pcie_msi_hardware_count() == 1);
  assert(irq_pcie_msi_last_status() == pending);
  assert(irq_pcie_msi_last_time_us() == 1234);
  assert(!memcmp(&frame, &original, sizeof(frame)));

  // Neither spurious nor software-only notification erases hardware evidence.
  prepare(1023);
  irq_dispatch(&frame);
  assert(!strcmp(operations, "A") && irq_count() == 3);
  pending = 0;
  prepare(GIC_IRQ_PCIE_MSI);
  irq_dispatch(&frame);
  assert(!strcmp(operations, "AQDE") && irq_count() == 4);
  assert(irq_pcie_msi_count() == 3 && irq_pcie_msi_hardware_count() == 1);
  assert(irq_pcie_msi_last_status() == 0x80000001);
  assert(irq_pcie_msi_last_time_us() == 1234);

  // Unexpected sources are fatal; do not issue a normal completion.
  prepare(42U | 0x3000U);
  if (!setjmp(fatal)) { irq_dispatch(&frame); assert(false); }
  assert(!strcmp(operations, "AF") && eoi_token == UINT32_MAX);
  assert(unexpected_id == 42 && unexpected_token == iar);
  assert(!memcmp(&frame, &original, sizeof(frame)));
  puts("IRQ acknowledgement, MSI evidence, EOI order and rejection: PASS");
  return 0;
}
