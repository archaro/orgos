#include "user_space_factory.h"
#include "kernel_map.h"
#include "kernel_address.h"
#include "mmu.h"
#include "page.h"
#include "el0_context.h"
#include "development_config.h"
#include "string.h"
#include "kernel_roots.h"
#include "process_space.h"

_Static_assert(PAGE_SIZE == MMU_PAGE_SIZE && EL0_APP_DATA_BYTES == 4*PAGE_SIZE &&
    EL0_STACK_BYTES == PAGE_SIZE && KERNEL_USER_TABLES == 5U &&
    USER_SPACE_ALLOCATIONS == KERNEL_USER_TABLES+2U &&
    USER_SPACE_PHYSICAL_PAGES == KERNEL_USER_TABLES+5U,
    "Factory allocation geometry");
typedef enum { FREE, BUILDING, CONSTRUCTED, REGISTERED, RETIRING,
  QUARANTINED } factory_state_t;
typedef struct { paddr_t address; unsigned int pages; } acquisition_t;
typedef struct {
  factory_state_t state;
  const application_t *application;
  uint64_t generation, borrow;
  process_ref_t process;
  acquisition_t ledger[USER_SPACE_ALLOCATIONS];
  unsigned int acquired;
  mmu_address_space_t space;
  mmu_table_ref_t tables[KERNEL_USER_TABLES];
  user_space_t description;
} factory_record_t;
static factory_record_t records[USER_SPACE_FACTORY_CAPACITY];
static uint64_t last_generation, last_borrow;
static bool constructing;
extern char __el0_text_start[], __el0_text_end[];

// Permanent reservations belong to the same owner as every user ledger.
static const kernel_layout_t *boot_layout;
bool user_space_init(const kernel_layout_t *layout) {
  if (boot_layout || !kernel_layout_valid(layout)) return false;
  boot_layout=layout;
  return true;
}
const kernel_layout_t *user_space_boot_layout(void) { return boot_layout; }
bool user_space_policy_valid(const user_space_t *space) {
  return kernel_layout_valid(boot_layout) && user_space_owned(space) &&
      application_image_valid(space->image);
}

static factory_record_t *resolve(user_space_ref_t ref) {
  if (ref.slot >= USER_SPACE_FACTORY_CAPACITY || !ref.generation) return NULL;
  factory_record_t *r = &records[ref.slot];
  return r->state == REGISTERED && r->generation == ref.generation ? r : NULL;
}
static kernel_range_t extent(acquisition_t a) {
  return (kernel_range_t){a.address, a.address + (uint64_t)a.pages*PAGE_SIZE};
}
static bool overlap(kernel_range_t a, kernel_range_t b) {
  return a.start < b.end && b.start < a.end;
}
static bool ledger_valid(const factory_record_t *r) {
  const kernel_layout_t *layout = user_space_boot_layout();
  if (!layout || !r->acquired || r->acquired > USER_SPACE_ALLOCATIONS)
    return false;
  for (unsigned int n = 0; n < r->acquired; n++) {
    acquisition_t a = r->ledger[n];
    if (a.pages != (n ? 1U : 4U) ||
        !page_allocation_valid(a.address, a.pages) ||
        (uint64_t)a.pages > (UINT64_MAX-a.address)/PAGE_SIZE ||
        overlap(extent(a), layout->kernel)) return false;
    for (unsigned int m = 0; m < n; m++)
      if (overlap(extent(a), extent(r->ledger[m]))) return false;
  }
  for (unsigned int s = 0; s < USER_SPACE_FACTORY_CAPACITY; s++) {
    const factory_record_t *peer = &records[s];
    if (peer == r || peer->state == FREE) continue;
    if (peer->acquired > USER_SPACE_ALLOCATIONS) return false;
    for (unsigned int m = 0; m < peer->acquired; m++) {
      acquisition_t a = peer->ledger[m];
      if (a.pages != (m ? 1U : 4U) ||
          !page_allocation_valid(a.address, a.pages) ||
          (uint64_t)a.pages > (UINT64_MAX-a.address)/PAGE_SIZE) return false;
      for (unsigned int n = 0; n < r->acquired; n++)
        if (overlap(extent(a), extent(r->ledger[n]))) return false;
    }
  }
  return true;
}
static unsigned char *alias(acquisition_t a) {
  uint64_t bytes = (uint64_t)a.pages*PAGE_SIZE;
  unsigned char *p = kernel_ram_pointer(a.address, bytes);
  paddr_t pa;
  if (!p || ((uintptr_t)p & (PAGE_SIZE-1)) ||
      !kernel_pointer_physical(p, bytes, &pa) || pa != a.address) return NULL;
  return p;
}
static bool backing_valid(user_backing_t b, acquisition_t a) {
  unsigned char *p = alias(a);
  return p && b.alias == p && b.physical.start == a.address &&
      b.physical.end == extent(a).end;
}
bool user_space_owned(const user_space_t *d) {
  if (!d || !boot_layout) return false;
  const factory_record_t *r = NULL;
  for (unsigned int n = 0; n < USER_SPACE_FACTORY_CAPACITY; n++)
    if (d->space == &records[n].space) { r = &records[n]; break; }
  if (!r || r->state == FREE || r->state == QUARANTINED ||
      !r->generation || r->acquired != USER_SPACE_ALLOCATIONS ||
      !ledger_valid(r) || (!application_catalogue_contains(r->application) ||
       d->image != &r->application->image) ||
      d->tables != r->tables || !backing_valid(d->writable, r->ledger[0]) ||
      !backing_valid(d->stack, r->ledger[1]) ||
      d->diagnostic.range.start != (uintptr_t)__el0_text_start ||
      d->diagnostic.range.end != (uintptr_t)__el0_text_end ||
      d->diagnostic.physical != (uintptr_t)__el0_text_start ||
      d->diagnostic.executable != !!ORGOS_DEVELOPMENT) return false;
  for (unsigned int n = 0; n < KERNEL_USER_TABLES; n++) {
    const mmu_table_ref_t *t = &r->tables[n];
    if (t->entries != (uint64_t *)alias(r->ledger[n+2]) || !t->entries ||
        t->physical != r->ledger[n+2].address ||
        t->level != (n == 0 ? 1U : n == 2 || n == 4 ? 3U : 2U)) return false;
  }
  return r->space.state == MMU_SPACE_EMPTY ||
      (r->space.tables == r->tables &&
       r->space.table_count == KERNEL_USER_TABLES &&
       r->space.root_physical == r->ledger[2].address);
}
bool user_space_registration_valid(const user_space_t *d, uint64_t gen) {
  if (!d || !gen) return false;
  for (unsigned int n = 0; n < USER_SPACE_FACTORY_CAPACITY; n++) {
    factory_record_t *r = &records[n];
    if (d == &r->description)
      return r->generation == gen &&
          (r->state == CONSTRUCTED || r->state == REGISTERED ||
           r->state == RETIRING) && user_space_owned(d);
  }
  return false;
}
bool user_space_lease_valid(user_space_borrow_t b) {
  factory_record_t *r = resolve(b.owner);
  return r && !r->process.instance && b.space == &r->description && b.token && b.token == r->borrow &&
      user_space_owned(&r->description);
}
bool user_space_retiring(const user_space_t *d, uint64_t gen) {
  for (unsigned int n = 0; n < USER_SPACE_FACTORY_CAPACITY; n++) {
    factory_record_t *r = &records[n];
    if (d == &r->description)
      return r->state == RETIRING && r->generation == gen && !r->borrow;
  }
  return false;
}
static bool idle_quiescent(void) {
  const mmu_address_space_t *idle = mmu_kernel_address_space();
  return idle && el0_context_foreground_quiescent() &&
      mmu_current_root() == idle->root_physical;
}
static user_space_result_t release(factory_record_t *r,
    user_space_result_t result) {
  // Registration failure must not be mistaken for proof that hardware
  // cannot reach an unpublished candidate. Recheck before any rollback.
  kernel_roots_t *roots = kernel_roots_current();
  bool unregistered = roots && kernel_roots_valid(roots);
  if (unregistered)
    for (unsigned int n = 0; n < roots->count; n++)
      if (roots->spaces[n] == &r->space) unregistered = false;
  if (!unregistered || !idle_quiescent() || r->borrow ||
      (r->process.instance ?
       !el0_context_release_space(r->process,
           (user_space_ref_t){(unsigned int)(r-records),r->generation}) :
       el0_context_space_attached(&r->description)) || !mmu_kernel_valid()) {
    r->state = QUARANTINED; return USER_SPACE_CORRUPT;
  }
  // Never use supplied descriptions or mutable table refs to free pages.
  if (r->acquired && !ledger_valid(r)) {
    r->state = QUARANTINED; return USER_SPACE_CORRUPT;
  }
  uint64_t flags = kernel_root_lock();
  r->description = (user_space_t){0};
  r->space = (mmu_address_space_t){0};
  memset(r->tables, 0, sizeof(r->tables));
  while (r->acquired) {
    acquisition_t a = r->ledger[r->acquired-1];
    if (!page_free_run(a.address, a.pages)) {
      r->state = QUARANTINED;
      kernel_root_unlock(flags); return USER_SPACE_CORRUPT;
    }
    r->acquired--;
  }
  // Metadata last. Global generation/borrow sequences are never reset.
  memset(r, 0, sizeof(*r));
  kernel_root_unlock(flags);
  return result;
}
user_space_result_t user_space_create(const application_t *application,
    user_space_contents_t contents,
    user_space_ref_t *created) {
  if (!application_catalogue_contains(application) || !created || constructing || !idle_quiescent() ||
      (contents != USER_SPACE_APPLICATION && contents != USER_SPACE_DIAGNOSTIC) ||
      (contents == USER_SPACE_DIAGNOSTIC && !ORGOS_DEVELOPMENT))
    return USER_SPACE_REJECTED;
  if (!user_space_boot_layout() || last_generation == UINT64_MAX)
    return USER_SPACE_UNAVAILABLE;
  if (!mmu_kernel_valid()) return USER_SPACE_CORRUPT;
  unsigned int slot = 0;
  for (; slot < USER_SPACE_FACTORY_CAPACITY; slot++)
    if (records[slot].state == FREE) break;
  if (slot == USER_SPACE_FACTORY_CAPACITY) return USER_SPACE_UNAVAILABLE;
  constructing = true;
  factory_record_t *r = &records[slot];
  r->state = BUILDING; r->generation = last_generation + 1;
  r->application=application;
  user_space_result_t result = USER_SPACE_FAILED;
  for (unsigned int n = 0; n < USER_SPACE_ALLOCATIONS; n++) {
    unsigned int count = n ? 1 : 4;
    paddr_t pa;
    if (!(n ? page_alloc(&pa) : page_alloc_run(4, 1, &pa))) {
      result = USER_SPACE_UNAVAILABLE; goto failed;
    }
    // Log successful acquisition before any validation, alias or access.
    uint64_t flags = kernel_root_lock();
    r->ledger[r->acquired] = (acquisition_t){pa, count};
    r->acquired++;
    kernel_root_unlock(flags);
    if (!ledger_valid(r)) { result = USER_SPACE_CORRUPT; goto failed; }
  }
  unsigned char *data = alias(r->ledger[0]), *stack = alias(r->ledger[1]);
  if (!data || !stack) goto failed;
  for (unsigned int n = 0; n < KERNEL_USER_TABLES; n++) {
    uint64_t *p = (uint64_t *)alias(r->ledger[n+2]);
    if (!p) goto failed;
    r->tables[n] = (mmu_table_ref_t){p, r->ledger[n+2].address,
        n == 0 ? 1U : n == 2 || n == 4 ? 3U : 2U};
  }
  r->description = (user_space_t){.space = &r->space,
      .image = &application->image, .tables = r->tables,
      .writable = {extent(r->ledger[0]), data},
      .stack = {extent(r->ledger[1]), stack},
      .diagnostic = {{(uintptr_t)__el0_text_start, (uintptr_t)__el0_text_end},
          (uintptr_t)__el0_text_start, !!ORGOS_DEVELOPMENT}};
  if (!user_space_policy_valid(&r->description)) goto failed;
  memset(data, 0, EL0_APP_DATA_BYTES); memset(stack, 0, EL0_STACK_BYTES);
  const application_image_t *image = &application->image;
  if (contents == USER_SPACE_APPLICATION)
    memcpy(data + image->data_start - image->writable.start,
        image->data_template, image->data_size);
  if (!kernel_user_build(&r->description) ||
      !kernel_user_valid(&r->description)) goto failed;
  r->state = CONSTRUCTED;
  if (!kernel_roots_register_user(&r->description, r->generation)) goto failed;
  r->state = REGISTERED;
  last_generation = r->generation;
  *created = (user_space_ref_t){slot, r->generation};
  constructing = false; return USER_SPACE_OK;
failed:
  if (result == USER_SPACE_CORRUPT) r->state = QUARANTINED;
  else result = release(r, result);
  constructing = false; return result;
}
bool user_space_borrow(user_space_ref_t owner, user_space_borrow_t *out) {
  factory_record_t *r = resolve(owner);
  if (!out || !r || r->process.instance || r->borrow || last_borrow == UINT64_MAX ||
      constructing || !idle_quiescent() || !user_space_owned(&r->description))
    return false;
  r->borrow = ++last_borrow;
  *out = (user_space_borrow_t){owner, r->borrow, &r->description};
  return true;
}
bool user_space_return(user_space_borrow_t b) {
  if (!user_space_lease_valid(b) || !idle_quiescent()) return false;
  factory_record_t *r = resolve(b.owner);
  if (r->space.state != MMU_SPACE_SEALED) return false;
  r->borrow = 0; return true;
}
bool user_space_borrows_active(void) {
  for (unsigned int n=0;n<USER_SPACE_FACTORY_CAPACITY;n++)
    if (records[n].borrow) return true;
  return false;
}
static user_space_result_t destroy(user_space_ref_t owner,
    process_ref_t process) {
  if (owner.slot < USER_SPACE_FACTORY_CAPACITY && owner.generation &&
      records[owner.slot].generation == owner.generation &&
      records[owner.slot].state == QUARANTINED) return USER_SPACE_CORRUPT;
  factory_record_t *r = resolve(owner);
  if (!r || r->process.slot != process.slot ||
      r->process.instance != process.instance ||
      (process.instance && !el0_context_release_space(process,owner)) ||
      constructing || r->borrow || !idle_quiescent() ||
      r->space.state == MMU_SPACE_ACTIVE ||
      (!process.instance &&
       el0_context_space_attached(&r->description))) return USER_SPACE_REJECTED;
  if (!user_space_policy_valid(&r->description) ||
      !kernel_user_valid(&r->description) || !mmu_kernel_valid())
    return USER_SPACE_CORRUPT;
  r->state = RETIRING;
  if (!kernel_roots_unregister_user(&r->description, r->generation)) {
    r->state = REGISTERED; return USER_SPACE_CORRUPT;
  }
  return release(r, USER_SPACE_OK);
}

user_space_result_t user_space_destroy(user_space_ref_t owner) {
  return destroy(owner,(process_ref_t){0});
}
user_space_result_t user_space_destroy_process(user_space_ref_t owner,
    process_ref_t process) {
  return process.instance ? destroy(owner,process) : USER_SPACE_REJECTED;
}
bool user_space_attach(user_space_ref_t owner, process_ref_t process,
    const user_space_t **out) {
  factory_record_t *r = resolve(owner);
  if (!out || !r || !process.instance || process.slot >= PROCESS_CAPACITY ||
      r->process.instance || r->borrow || !idle_quiescent() ||
      !el0_context_empty(process.slot) || !kernel_user_valid(&r->description) ||
      !mmu_kernel_valid()) return false;
  for (unsigned int n=0;n<USER_SPACE_FACTORY_CAPACITY;n++)
    if (records[n].process.instance &&
        records[n].process.slot == process.slot) return false;
  r->process = process;
  *out = &r->description;
  return true;
}
const user_space_t *user_space_process_space(user_space_ref_t owner,
    process_ref_t process) {
  factory_record_t *r = resolve(owner);
  return r && process.instance && r->process.slot == process.slot &&
      r->process.instance == process.instance && user_space_owned(&r->description)
      ? &r->description : NULL;
}
bool user_space_process_associated(user_space_ref_t owner,
    process_ref_t process, const user_space_t *space) {
  factory_record_t *r = resolve(owner);
  return r && process.instance && !r->borrow &&
      r->process.slot == process.slot && r->process.instance == process.instance &&
      space == &r->description && r->space.state == MMU_SPACE_SEALED;
}
bool user_space_process_retiring(const user_space_t *space, uint64_t gen) {
  for (unsigned int n=0;n<USER_SPACE_FACTORY_CAPACITY;n++) {
    factory_record_t *r=&records[n];
    if (space == &r->description)
      return r->state == RETIRING && r->generation == gen &&
          r->process.instance && !r->borrow &&
          el0_context_release_space(r->process,(user_space_ref_t){n,gen});
  }
  return false;
}

bool user_space_get_accounting(user_space_accounting_t *out) {
  if (!out) return false;
  *out=(user_space_accounting_t){.metadata_bytes=sizeof(records)+el0_context_storage_bytes()};
  user_space_accounting_t result=*out;
  if (!user_space_boot_layout()) return false;
  for (unsigned int n=0;n<USER_SPACE_FACTORY_CAPACITY;n++) {
    const factory_record_t *r=&records[n];
    if (r->state==FREE) continue;
    if (r->acquired>USER_SPACE_ALLOCATIONS) return false;
    uint64_t pages=0;
    for (unsigned int a=0;a<r->acquired;a++) {
      if (r->ledger[a].pages!=(a ? 1U : 4U) ||
          !page_allocation_valid(r->ledger[a].address,r->ledger[a].pages)) return false;
      pages+=r->ledger[a].pages;
    }
    result.pages+=pages;
    if (r->state==QUARANTINED) result.quarantined_pages+=pages;
    else if (!r->process.instance) result.unadmitted_pages+=pages;
    else {
      el0_context_info_t info;
      if (!el0_context_get_info(r->process.slot,&info) ||
          info.instance!=r->process.instance) return false;
      if (info.space_corrupt) result.quarantined_pages+=pages;
      else if (info.lifetime==EL0_INSTANCE_LIVE) result.live_pages+=pages;
      else if (info.lifetime==EL0_INSTANCE_TERMINATED) result.retained_pages+=pages;
      else return false;
    }
  }
  *out=result;return true;
}
