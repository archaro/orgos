#pragma once
#include <stdbool.h>
#include <stdint.h>

// Internal EL1 boundary; exactly four existing foreground signatures.
typedef struct {
  void (*usb)(void);
  void (*midi)(void);
  bool (*poll)(void);
  void (*delay)(uint32_t);
} kernel_services_t;
typedef struct {
  uint64_t pc, sp;
} runtime_observation_t;
typedef struct {
  runtime_observation_t high[4];
  uint64_t entered[4], completed[4];
  uint64_t low_pc[4], low_sp[4], caller[4];
} runtime_evidence_t;
extern const kernel_services_t kernel_runtime_services;
void kernel_runtime_iteration(runtime_evidence_t *e);
__attribute__((noreturn)) void kernel_foreground_loop(runtime_evidence_t *e);

#ifndef __ASSEMBLER__
#include "mmu_high_test.h"
typedef struct {
  vaddr_t start, end, entry, entry_site, services;
  paddr_t code_lma, services_lma;
  vaddr_t returned[4], observed[4], low_entry[4], low_site[4];
} runtime_manifest_t;
typedef struct {
  bool active, verified, services_verified;
  runtime_manifest_t manifest;
  runtime_evidence_t evidence;
  mmu_high_hw_state_t live;
  vaddr_t observed_entry, entry_sp, observed_foreground;
  paddr_t observed_pa, foreground_pa;
  uint64_t daif;
} runtime_report_t;
// Private preflight; caller holds DAIF. Rejection publishes no region.
bool kernel_runtime_prepare(mmu_high_test_control_t *owner,
    const runtime_manifest_t *m, const kernel_services_t *services);
__attribute__((noreturn)) void kernel_runtime_enter(void);
__attribute__((noreturn)) void kernel_runtime_enter_owner(
    mmu_high_test_control_t *owner, const runtime_manifest_t *m,
    const kernel_services_t *services);
void kernel_runtime_complete(vaddr_t pc, vaddr_t sp);
bool kernel_runtime_report(runtime_report_t *r);
// Fixed low service adapters: record the real high caller, then use the
// established driver/service API. No duplicated service state.
void runtime_usb(void);
void runtime_midi(void);
bool runtime_poll(void);
void runtime_delay(uint32_t ms);
__attribute__((noreturn)) void kernel_runtime_jump(vaddr_t entry,
    runtime_evidence_t *e, vaddr_t *handoff_sp);
#endif
