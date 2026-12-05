// SPDX-License-Identifier: MIT
#pragma once
#include "application_image.h"
#include "el0_diag_support.h"

// Bounded foreground test oracles only. The context module owns lifecycle.
typedef struct {
  el0_context_info_t info;
  exception_frame_t frame;
  bool has_frame;
  unsigned char stack[EL0_APP_PAGE_SIZE], data[EL0_APP_PAGE_SIZE];
} application_diag_snapshot_t;

typedef struct {
  application_diag_snapshot_t before[EL0_CONTEXT_COUNT];
  uint64_t owned[EL0_CONTEXT_COUNT];
  unsigned int checks, failures;
  mmu_info_t initial_mmu;
  const char *name;
} application_diag_state_t;

extern application_diag_state_t app_diag;

void app_diag_begin(const char *name);
void app_diag_check(bool ok, unsigned int id, const char *what);
bool app_diag_zero(const void *memory, size_t size);
void app_diag_snapshot(void);
void app_diag_unchanged(unsigned int id);
void app_diag_idle(void);
bool app_diag_remember(unsigned int id, bool started);
bool app_diag_reset(unsigned int id);
void app_diag_initialised(unsigned int id);
void app_diag_execution_snapshot(unsigned int id);
void app_diag_execution_environment(void);
void app_diag_execution_preserved(unsigned int id);
bool app_diag_start(unsigned int id);
