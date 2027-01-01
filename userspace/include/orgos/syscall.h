#pragma once

#include <orgos/runtime.h>

typedef struct {
  orgos_status_t status;
  uint64_t context_id; // Meaningful on SYSCALL_OK; zero is a valid ID.
} orgos_context_result_t;

orgos_status_t orgos_nop(void);
// End this scheduling opportunity; does not require another runnable process.
orgos_status_t orgos_yield(void);
// Absolute orgos_get_uptime() deadline. Future intervals must fit the unsigned
// half-range (SYSCALL_SLEEP_MAX_US); exactly half-range returns EINVAL. Values
// in the past half-range return immediately. Return may be late, never early
// for a supported future deadline. Clock addition/subtraction is modulo 2^64.
orgos_status_t orgos_sleep_until(uint64_t deadline_us);
typedef struct { uint64_t events, midi_resource, deadline_us; } orgos_wait_t;
typedef struct { orgos_status_t status; uint64_t events; } orgos_wait_result_t;
// Select SYSCALL_WAIT_TERMINAL/MIDI/DEADLINE. No input is consumed.
// Unselected scalar fields must be zero; deadline zero is valid when selected.
// Success reports all observed conditions, including *_LOST/FAILED. Read/status
// afterward for details; readiness is neither reservation nor consumption.
orgos_wait_result_t orgos_wait(const orgos_wait_t *wait);
orgos_context_result_t orgos_get_context_id(void);
