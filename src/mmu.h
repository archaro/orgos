#pragma once

#include <stdint.h>
#include <stdbool.h>

#include "physmem.h"
#include "mmu_tables.h"
#include "user_space.h"
#include "user_space_factory.h"
#include "process_ref.h"

typedef struct {
  uint64_t id_aa64mmfr0;
  uint64_t sctlr;
  uint64_t tcr;
  uint64_t mair;
  uint64_t ttbr0;
  uint64_t ttbr1;
} mmu_info_t;

void mmu_get_info(mmu_info_t *info);

bool mmu_enabled(void);
bool mmu_granule_4k_supported(void);

unsigned int mmu_physical_address_bits(void);
uint64_t mmu_ram_mapped_bytes(void);

typedef struct {
  uint64_t virtual_address;
  uint64_t physical_address;
  uint64_t par;
  uint8_t fault_status;
  bool fault;
} mmu_translation_t;
bool mmu_translate(uint64_t address, mmu_translation_t *result);
bool mmu_translate_write(uint64_t address, mmu_translation_t *result);

bool mmu_inspect(uint64_t address, mmu_descriptor_info_t *info);

bool mmu_init(const physmem_map_t *memory);
// Static boot-failure stage; not a recoverable runtime error interface.
const char *mmu_init_error(void);

// One permanent idle TTBR0 root and occupied factory roots. Development
// also retains two serial-test roots. Admitted mappings remain immutable.
const mmu_address_space_t *mmu_kernel_address_space(void);
// Only an admitted SEALED space can be selected; invalid requests do not
// change hardware or active identity. Foreground or owned exception return
// only, including the application watchdog's explicit IRQ continuation.
bool mmu_activate_address_space(const mmu_address_space_t *space);
bool mmu_restore_kernel_space(void);
bool mmu_activate_process_space(process_ref_t process);
// Runtime selection requires a current scoped borrow, not a raw pointer.
bool mmu_activate_borrowed_space(user_space_borrow_t borrow);
// Factory-private publication/removal. Removal always invalidates all EL1
// translations through the established no-ASID sequence before returning.
bool mmu_register_user_space(const user_space_t *space, uint64_t generation);
bool mmu_unregister_user_space(const user_space_t *space, uint64_t generation);
// Actual TTBR0_EL1, including any unexpected ASID/CnP bits for diagnosis.
paddr_t mmu_current_root(void);

// Hardware stage-1 EL0 read/write probe in the currently selected space.
// No target load/store and no conversion of the PA result to a pointer.
bool mmu_translate_user(uint64_t address, bool write,
    mmu_translation_t *result);

const mmu_address_space_t *mmu_high_address_space(void);
bool mmu_user_mappings_ready(void);
// Only inside an already fully audited, synchronous foreground service
// claim. Tables remain sealed and mutation APIs reject them. Recheck live
// hardware, registrations and ownership; full audit again before completion.
// No validation result is retained across claims, entries or root changes.
bool mmu_user_mappings_live(void);
bool mmu_kernel_valid(void);

// Optional foreground profiling of mmu_kernel_valid(), not root switches.
// Start clears counters; stop preserves them. Profiling never skips checks.
typedef struct {
  bool active;
  uint64_t calls, failures, total_us, max_us;
} mmu_audit_info_t;
void mmu_audit_start(void);
void mmu_audit_stop(void);
void mmu_audit_read(mmu_audit_info_t *info);
