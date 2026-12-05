#pragma once

#include <stdint.h>
#include <stdbool.h>

void uart_init(uint32_t clock_hz, uint32_t baud);
// Trusted foreground only, one consumer and serialised writers on core 0.
// One FIFO status read; false writes nothing. True submits the raw byte,
// without newline conversion or a physical-delivery guarantee.
bool uart_try_putc(uint8_t value);
// Trusted blocking output; may wait indefinitely for FIFO space.
void uart_putc(char c);
// Advisory observation only; does not reserve a byte.
bool uart_has_data(void);
// False for NULL or an observed empty ring, without changing *value/tail.
// Otherwise consumes the oldest unsigned byte; never waits for input.
bool uart_try_getc(uint8_t *value);
// Trusted blocking input, using the same sole foreground consumer.
char uart_getc(void);
// Trusted foreground only. Save/mask/restore DAIF using the kernel helper,
// discard the current software queue, then observe hardware RXFE once.
// Does not read DR or wait. False means hardware input still needs IRQ
// progress; true is only an empty observation, not a persistent guarantee.
bool uart_rx_discard_pending(void);
void uart_enable_rx_irq(void);
void uart_handle_irq(void);
// Software-ring incoming drops and intentional discards, independently
// counted modulo 2^32. Neither measures hardware receive losses.
uint32_t uart_rx_overruns(void);
uint32_t uart_rx_discards(void);
