#pragma once

// OrgOS AArch64 ABI: svc #0; x8 operation; x0..x5 arguments.
// Return x0 signed status, x1 unsigned result (zero on failure).
// x2..x30, SP_EL0 and saved PSTATE are preserved; ELR already follows SVC.
// Negative statuses occupy the two's-complement 64-bit register encoding.
// These constants are also suitable for preprocessed assembly.
#define SYSCALL_SVC 0
#define SYSCALL_NOP 0
#define SYSCALL_GET_CONTEXT_ID 1
#define SYSCALL_IPC_CALL 2
// APPLICATION only: x0 canonical signed int32; x1..x5 zero. No return.
#define SYSCALL_EXIT 3
// APPLICATION only: x0 absolute timer_uptime_us(); x1..x5 zero.
#define SYSCALL_SLEEP_UNTIL 4
// APPLICATION only: x0 selection, x1 exact MIDI resource, x2 uptime deadline;
// x3..x5 zero. Result is a mask; failure bits are results, not request flags.
#define SYSCALL_WAIT 5
#define SYSCALL_WAIT_TERMINAL 1
#define SYSCALL_WAIT_MIDI 2
#define SYSCALL_WAIT_DEADLINE 4
#define SYSCALL_WAIT_SELECTION 7
#define SYSCALL_WAIT_TERMINAL_LOST 8
#define SYSCALL_WAIT_MIDI_FAILED 16
#define SYSCALL_WAIT_RESULTS 31
// Serial clock ordering: maximum supported future interval, microseconds.
#define SYSCALL_SLEEP_MAX_US 0x7fffffffffffffffULL
#define SYSCALL_OK 0
#define SYSCALL_ENOSYS (-1)
#define SYSCALL_EINVAL (-2)
#define SYSCALL_EFAULT (-3)
#define SYSCALL_EMSGSIZE (-4)
#define SYSCALL_ENOENT (-5)
#define SYSCALL_EACCES (-6)
#define SYSCALL_ENOBUFS (-7)
