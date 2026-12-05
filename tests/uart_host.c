// SPDX-License-Identifier: MIT
// The included temporary source retains the actual driver/ring logic.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MMIO_BASE 0xfe000000UL
static uint32_t mmio_read(uintptr_t address);
static void mmio_write(uintptr_t address, uint32_t value);
uint64_t kernel_irq_lock(void);
void kernel_irq_unlock(uint64_t flags);
static void test_barrier(const char *domain);

#include "uart_under_test.c"

static uint8_t hardware[512], transmitted[512];
static unsigned int hardware_head, hardware_tail;
static unsigned int status_reads, data_reads, data_writes, other_writes;
static uint64_t daif;
static unsigned int locks, unlocks, barriers;
static bool tx_full, inject_after_status;
static unsigned int tx_full_reads, inject_at_barrier;
static bool in_irq;

static void arrive(uint8_t value) {
  assert(hardware_head < sizeof(hardware));
  hardware[hardware_head++] = value;
}

static void deliver_irq(void) {
  assert(!(daif & 0x80U) && !in_irq);
  in_irq = true;
  uart_handle_irq();
  in_irq = false;
}

static uint32_t mmio_read(uintptr_t address) {
  if (address == UART0_FR) {
    status_reads++;
    uint32_t result = hardware_head == hardware_tail ? UART_FR_RXFE : 0;
    if (tx_full || tx_full_reads) {
      result |= UART_FR_TXFF;
      if (tx_full_reads)
        tx_full_reads--;
    }
    if (inject_after_status) {
      inject_after_status = false;
      arrive(0xe7); // Arrives after this status observation.
    }
    return result;
  }
  assert(address == UART0_DR && in_irq);
  assert(hardware_tail < hardware_head);
  data_reads++;
  return hardware[hardware_tail++];
}

static void mmio_write(uintptr_t address, uint32_t value) {
  if (address == UART0_DR) {
    assert(value <= UINT8_MAX && data_writes < sizeof(transmitted));
    transmitted[data_writes++] = (uint8_t)value;
  } else {
    assert(address == UART0_ICR);
    other_writes++;
  }
}

uint64_t kernel_irq_lock(void) {
  uint64_t previous = daif;
  daif |= 0x3c0U; // Actual kernel helper masks all DAIF classes.
  locks++;
  return previous;
}

void kernel_irq_unlock(uint64_t flags) {
  assert((daif & 0x3c0U) == 0x3c0U);
  daif = flags;
  unlocks++;
  if (!(daif & 0x80U) && hardware_head != hardware_tail)
    deliver_irq();
}

static void test_barrier(const char *domain) {
  assert(!strcmp(domain, "ish") || !strcmp(domain, "sy"));
  if (in_irq)
    return;
  barriers++;
  if (inject_at_barrier && barriers == inject_at_barrier) {
    inject_at_barrier = 0;
    arrive(0xda);
    deliver_irq();
  }
}

static void reset(void) {
  rx_head = rx_tail = rx_overruns = rx_discards = 0;
  hardware_head = hardware_tail = 0;
  status_reads = data_reads = data_writes = other_writes = 0;
  daif = 0;
  locks = unlocks = barriers = inject_at_barrier = tx_full_reads = 0;
  tx_full = inject_after_status = in_irq = false;
}

static void receive(unsigned int count, unsigned int seed) {
  for (unsigned int i = 0; i < count; i++)
    arrive((uint8_t)(seed + i));
  deliver_irq();
  hardware_head = hardware_tail = 0;
}

static void read_bytes(unsigned int count, unsigned int seed) {
  for (unsigned int i = 0; i < count; i++) {
    uint8_t value = 0x55;
    assert(uart_try_getc(&value) && value == (uint8_t)(seed + i));
  }
}

static void receive_tests(void) {
  reset();
  uint8_t value = 0x69;
  assert(!uart_has_data());
  assert(!uart_try_getc(NULL) && !uart_try_getc(&value));
  assert(value == 0x69 && rx_tail == 0 && !status_reads && !data_reads);
  receive(1, 0xff);
  assert(uart_has_data() && !uart_try_getc(NULL) && rx_tail == 0);
  read_bytes(1, 0xff);
  receive(255, 0); // Includes NUL and every high-bit value through 254.
  assert(((rx_head - rx_tail) & RX_MASK) == 255);
  receive(2, 0x70);
  assert(uart_rx_overruns() == 2 && !uart_rx_discards());
  read_bytes(255, 0);
  assert(!uart_try_getc(&value) && value == 0x69 && rx_tail == 0);
  receive(200, 0x30);
  read_bytes(180, 0x30);
  receive(100, 0xa0); // Producer and consumer cross the ring end.
  read_bytes(20, 0x30 + 180);
  read_bytes(100, 0xa0);
  assert(!uart_has_data());
  uint32_t tail = rx_tail;
  value = 0x69;
  assert(!uart_try_getc(&value) && value == 0x69 && rx_tail == tail);
  receive(1, 0x80);
  assert((uint8_t)uart_getc() == 0x80);

  // Append after availability, then after payload access but before tail.
  for (unsigned int point = 1; point <= 2; point++) {
    reset();
    receive(1, 0xab);
    inject_at_barrier = point;
    assert(uart_try_getc(&value) && value == 0xab && rx_tail == 1);
    read_bytes(1, 0xda);
    reset();
    receive(255, 0);
    inject_at_barrier = point;
    assert(uart_try_getc(&value) && value == 0 && rx_tail == 1);
    assert(uart_rx_overruns() == 1); // Slot not released before payload read.
    read_bytes(254, 1);
  }
  reset();
  assert(!uart_try_getc(&value));
  receive(1, 0); // An empty observation does not exclude a later arrival.
  read_bytes(1, 0);
  puts("UART receive: PASS");
}

static void transmit_tests(void) {
  reset();
  const bool full[] = {true, false, true, false, false};
  const uint8_t bytes[] = {0, 0, 0x80, 0x80, 0xff};
  for (unsigned int i = 0; i < sizeof(bytes); i++) {
    tx_full = full[i];
    unsigned int before = data_writes;
    assert(uart_try_putc(bytes[i]) == !full[i]);
    assert(status_reads == i + 1);
    assert(data_writes == before + !full[i]);
    if (!full[i])
      assert(transmitted[data_writes - 1] == bytes[i]);
  }
  assert(!data_reads && !other_writes);
  tx_full = false;
  tx_full_reads = 2;
  unsigned int before = status_reads;
  uart_putc((char)0xe9);
  assert(status_reads == before + 3 && transmitted[data_writes - 1] == 0xe9);
  before = status_reads;
  uart_putc('\n');
  assert(status_reads == before + 1 && transmitted[data_writes - 1] == '\n');
  puts("UART transmit: PASS");
}

static void discard_once(bool expected, unsigned int count) {
  unsigned int reads = status_reads, data = data_reads, writes = other_writes;
  uint32_t overruns = uart_rx_overruns(), discarded = uart_rx_discards();
  uint32_t head = rx_head;
  uint64_t flags = daif;
  assert(uart_rx_discard_pending() == expected);
  assert(daif == flags && locks == unlocks);
  assert(status_reads == reads + 1 && data_reads == data);
  assert(other_writes == writes && !data_writes && rx_head == head);
  assert(rx_tail == head && uart_rx_overruns() == overruns);
  assert(uart_rx_discards() == (uint32_t)(discarded + count));
}

static void discard_tests(void) {
  reset();
  discard_once(true, 0);
  receive(20, 0);
  discard_once(true, 20);
  receive(230, 0);
  read_bytes(220, 0);
  receive(30, 0); // Wrapped queued extent: 40 bytes.
  discard_once(true, 40);
  receive(256, 0);
  assert(uart_rx_overruns() == 1);
  discard_once(true, 255);
  rx_discards = UINT32_MAX - 1;
  receive(3, 0);
  discard_once(true, 3);
  assert(uart_rx_discards() == 1);

  // Every prior DAIF combination survives; queued hardware is not read.
  for (unsigned int bits = 0; bits < 16; bits++) {
    reset();
    receive(2, 0);
    daif = bits << 6;
    discard_once(true, 2);
  }
  reset();
  daif = 0x80U;
  arrive(0xf1);
  for (unsigned int i = 0; i < 10; i++) {
    discard_once(false, 0);
    arrive((uint8_t)i); // Continuing input cannot extend a discard call.
  }
  assert(hardware_tail == 0 && !uart_rx_discards());
  daif = 0;
  deliver_irq();
  discard_once(true, 11);

  // Hardware data can trigger an IRQ immediately after mask restoration.
  reset();
  receive(2, 0);
  arrive(0xf1);
  assert(!uart_rx_discard_pending());
  assert(!daif && uart_rx_discards() == 2 && rx_head != rx_tail);
  read_bytes(1, 0xf1);
  reset();
  inject_after_status = true;
  assert(uart_rx_discard_pending()); // Empty observation, then new epoch.
  read_bytes(1, 0xe7);
  assert(!uart_rx_discards());
  puts("UART discard: PASS");
}

int main(void) {
  receive_tests();
  transmit_tests();
  discard_tests();
  return 0;
}
