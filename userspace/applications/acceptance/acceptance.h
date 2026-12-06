#pragma once

// Private acceptance protocol, shared only with the trusted diagnostic.
// Zero mode preserves the original calculation/NOP/sentinel behaviour.
#define ACCEPTANCE_EXECUTE 1
#define ACCEPTANCE_STORE_TEXT 2
#define ACCEPTANCE_STORE_CONSTANT 3
#define ACCEPTANCE_GUARD 4
#define ACCEPTANCE_EXECUTE_DATA 5
#define ACCEPTANCE_EXECUTE_CONSTANT 6
#define ACCEPTANCE_PEER_ALIAS 7
#define ACCEPTANCE_DIAGNOSTIC_SVC 8
#define ACCEPTANCE_EXIT 9
#define ACCEPTANCE_COMPLETE 10
#define ACCEPTANCE_EXIT_REJECT 11
#define ACCEPTANCE_WRAPPERS 12
#define ACCEPTANCE_CONSOLE 13
#define ACCEPTANCE_CONSOLE_API 14
#define ACCEPTANCE_CONSOLE_API_MARKER "EL0 console API: READY\r\n"
#define ACCEPTANCE_CONSOLE_API_INPUT "api!"
#define ACCEPTANCE_CONSOLE_INPUT_SIZE 4
#define ACCEPTANCE_CONSOLE_MARKER "EL0 console IPC: READY\r\n"
#define ACCEPTANCE_WRAPPER_CALLS 9
#define ACCEPTANCE_EXIT_RETURNED 99

#ifndef __ASSEMBLER__
struct acceptance_control {
  unsigned long mode, target, phase, failures, verified;
  unsigned long initial, zero, result, stack, private_end;
  unsigned char buffer[64];
  unsigned long context_id; // Full-width observed reusable-wrapper result.
};
struct acceptance_wrapper_buffer {
  unsigned char left[8], data[16], right[8];
};
struct acceptance_reply { long status; unsigned long length; };
unsigned long acceptance_run(void);
#endif
