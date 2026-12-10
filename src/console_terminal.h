#pragma once

// Core-0 foreground only, after USB/MIDI service and terminal reconciliation.
// At most one application entry plus its syscall service; no internal resume loop.
void console_terminal_step(void);
