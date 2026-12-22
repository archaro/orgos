#include "development_config.h"
#include <stdint.h>

#include "mmio.h"
#include "gic.h"
#include "kernel_address.h"

#define GICD_BASE 0xff841000UL
#define GICC_BASE 0xff842000UL

// GIC distributor registers.
#define GICD_CTLR       (GICD_BASE + 0x000)
#define GICD_TYPER      (GICD_BASE + 0x004)
#define GICD_ISENABLER  (GICD_BASE + 0x100)
#define GICD_ICENABLER  (GICD_BASE + 0x180)
#define GICD_ISPENDR    (GICD_BASE + 0x200)
#define GICD_ICPENDR    (GICD_BASE + 0x280)
#define GICD_IPRIORITYR (GICD_BASE + 0x400)
#define GICD_ITARGETSR  (GICD_BASE + 0x800)
#define GICD_ICFGR      (GICD_BASE + 0xc00)

// GIC CPU-interface registers.
#define GICC_CTLR       (GICC_BASE + 0x000)
#define GICC_PMR        (GICC_BASE + 0x004)
#define GICC_IAR        (GICC_BASE + 0x00c)
#define GICC_EOIR       (GICC_BASE + 0x010)

static inline void write_byte(uintptr_t address, uint8_t value) {
  *(volatile uint8_t *)kernel_device_pointer(address, 1) = value;
}

void gic_init(void) {
  const uint32_t id = GIC_IRQ_UART0;

  // Begin with our intended IRQ disabled.
  // ISENABLER / ICENABLER are write-one registers.
  // Writing one bit changes only that interrupt.
  mmio_write(GICD_ICENABLER + 4U * (id / 32U), 1U << (id % 32U));

  // The firmware establishes interrupt security groups
  // before entering Non-secure execution.
  // GICD_IGROUPR is not writable from our EL1 context.

  // Give UART0 priority 0xa0.
  // Smaller numerical priorities represent
  // more urgent interrupts in the GIC.
  write_byte(GICD_IPRIORITYR + id, 0xa0);

  // Direct this shared interrupt to core 0.
  // Each SPI has an 8-bit target mask.
  // Bit zero corresponds to CPU interface 0.
  write_byte(GICD_ITARGETSR + id, 0x01);

// Permit all implemented interrupt priorities
// through the CPU interface.
  mmio_write(GICC_PMR, 0xff);

// Enable Group 1 delivery.
// In the non-secure GICv2 register view,
// bit 0 enables Group 1 interrupts.
  mmio_write(GICC_CTLR, 1U);
  mmio_write(GICD_CTLR, 1U);

  __asm__ volatile("dsb sy\nisb" ::: "memory");
}

void gic_enable_irq(uint32_t id) {
  mmio_write(GICD_ISENABLER + 4U * (id / 32U), 1U << (id % 32U));

  __asm__ volatile("dsb sy" ::: "memory");
}

void gic_execution_timer_stop(void) {
  // PPI 30 enable/pending state is banked to this CPU. No SPI target write.
  uint32_t bit = 1U << GIC_IRQ_EXECUTION_TIMER;
  mmio_write(GICD_ICENABLER, bit);
  __asm__ volatile("dsb sy" ::: "memory");
  mmio_write(GICD_ICPENDR, bit);
  __asm__ volatile("dsb sy\nisb" ::: "memory");
}

bool gic_execution_timer_prepare(void) {
  gic_execution_timer_stop();
  write_byte(GICD_IPRIORITYR + GIC_IRQ_EXECUTION_TIMER, 0x80U);
  // The per-core physical timer input is level-sensitive. Verify the
  // platform's PPI wiring/configuration rather than rewriting all PPIs.
  uint32_t shift = (GIC_IRQ_EXECUTION_TIMER % 16U) * 2U;
  uint32_t config = mmio_read(GICD_ICFGR + 4U);
  __asm__ volatile("dsb sy\nisb" ::: "memory");
  return !(config & (2U << shift)) &&
      !(mmio_read(GICD_ISENABLER) & (1U << GIC_IRQ_EXECUTION_TIMER)) &&
      *(volatile uint8_t *)kernel_device_pointer(
          GICD_IPRIORITYR + GIC_IRQ_EXECUTION_TIMER, 1) == 0x80U;
}

uint32_t gic_interrupt_capacity(void) {
  uint32_t typer = mmio_read(GICD_TYPER);

  return ((typer & 0x1fU) + 1U) * 32U;
}

bool gic_get_pcie_msi_info(gic_pcie_msi_info_t *info) {
  if (!info)
    return false;

  *info = (gic_pcie_msi_info_t){0};

  const uint32_t id = GIC_IRQ_PCIE_MSI;
  uint32_t supported = gic_interrupt_capacity();

  if (id >= supported)
    return false;

  uint32_t bit = 1U << (id % 32U);
  uint32_t offset = 4U * (id / 32U);
  info->enabled = (mmio_read(GICD_ISENABLER + offset) & bit) != 0U;
  info->pending = (mmio_read(GICD_ISPENDR + offset) & bit) != 0U;
  info->priority = *(volatile uint8_t *)
      kernel_device_pointer(GICD_IPRIORITYR + id, 1);
  info->targets = *(volatile uint8_t *)
      kernel_device_pointer(GICD_ITARGETSR + id, 1);

  uint32_t shift = (id % 16U) * 2U;
  uint32_t config = mmio_read(GICD_ICFGR + 4U * (id / 16U));

  info->edge_triggered = (config & (2U << shift)) != 0U;

  return true;
}

bool gic_prepare_pcie_msi(void) {
  const uint32_t id = GIC_IRQ_PCIE_MSI;

  uint32_t supported = gic_interrupt_capacity();
  if (id >= supported)
    return false;

  uint32_t bit = 1U << (id % 32U);
  uint32_t offset = 4U * (id / 32U);

  // Disable delivery while configuring the SPI.
  mmio_write(GICD_ICENABLER + offset, bit);
  __asm__ volatile("dsb sy" ::: "memory");

  // Interrupt security groups are configured by
  // Secure-state firmware, not by Non-secure EL1.

  // Give MSI the same priority as UART0.
  write_byte(GICD_IPRIORITYR + id, 0xa0U);

  // Route the shared interrupt to CPU interface 0.
  write_byte(GICD_ITARGETSR + id, 0x01U);

  // BCM2711 PCIe MSI uses level-high signalling.
  // In GICD_ICFGR, bit 2n+1 selects edge triggering.
  uint32_t shift = (id % 16U) * 2U;
  uintptr_t address = GICD_ICFGR + 4U * (id / 16U);
  uint32_t config = mmio_read(address);
  config &= ~(2U << shift);
  mmio_write(address, config);

  __asm__ volatile("dsb sy\nisb" ::: "memory");

  // Verify configuration without enabling delivery.
  gic_pcie_msi_info_t info;

  if (!gic_get_pcie_msi_info(&info))
    return false;

  return !info.enabled && !info.edge_triggered &&
      info.priority == 0xa0U && info.targets == 0x01U;
}

uint32_t gic_acknowledge(void) {
  return mmio_read(GICC_IAR);
}

void gic_end_irq(uint32_t token) {
// Write back the complete acknowledgement token,
// not merely the extracted interrupt ID.
  mmio_write(GICC_EOIR, token);
}

#if ORGOS_DEVELOPMENT
bool gic_pcie_msi_test_trigger(void) {
  const uint32_t id = GIC_IRQ_PCIE_MSI;

  gic_pcie_msi_info_t info = {0};
  if (!gic_get_pcie_msi_info(&info) || info.enabled || info.pending ||
      info.edge_triggered || info.priority != 0xa0U || info.targets != 0x01U)
    return false;

  uint32_t offset = 4U * (id / 32U);
  uint32_t bit = 1U << (id % 32U);

  // Software-pend the SPI before enabling it.
  // No PCIe device needs to generate an interrupt.
  mmio_write(GICD_ISPENDR + offset, bit);
  __asm__ volatile("dsb sy" ::: "memory");

  gic_enable_irq(id);

  return true;
}
#endif

void gic_pcie_msi_test_finish(void) {
  const uint32_t id = GIC_IRQ_PCIE_MSI;
  uint32_t offset = 4U * (id / 32U);
  uint32_t bit = 1U << (id % 32U);

  // Disable and clear the route after each notification. Both normal
  // MSI service and the software-pending diagnostic explicitly rearm it.
  mmio_write(GICD_ICENABLER + offset, bit);
  mmio_write(GICD_ICPENDR + offset, bit);

  __asm__ volatile("dsb sy" ::: "memory");
}

