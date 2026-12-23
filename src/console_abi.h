#pragma once

// Full-width selectors; raw byte payloads use the existing IPC limits.
#define IPC_ENDPOINT_CONSOLE 2
#define IPC_CONSOLE_READ 0
#define IPC_CONSOLE_WRITE 1
#define IPC_CONSOLE_WRITE_REPLY_SIZE 4

// Console application completion convention; preserves signed EXIT status.
#define CONSOLE_EXIT_RESTART 64
