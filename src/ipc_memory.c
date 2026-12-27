#include "ipc_internal.h"
#include "ipc_abi.h"
#include "el0_context.h"
#include "syscall_abi.h"
#include "memory_abi.h"
_Static_assert(IPC_MEMORY_SUMMARY_SIZE<=IPC_MAX_REPLY,"Memory reply bound");
#include "memory_information.h"
#include "application_authority.h"
#include "startup_observations.h"
#include "physmem.h"
#include "page.h"
#include "mmu.h"
#include "observation_wire.h"
#include "user_space_factory.h"
#include "kernel_image_layout.h"
_Static_assert(IPC_MEMORY_KERNEL_CAPACITY==KERNEL_IMAGE_LIMIT,"Memory image bound");
extern char __image_phys_start[],__image_phys_end[];

_Static_assert(IPC_MEMORY_BANK_CAPACITY == FDT_MAX_MEMORY_BANKS &&
    IPC_MEMORY_FDT_RESERVATION_CAPACITY == FDT_MAX_RESERVATIONS &&
    IPC_MEMORY_PHYSICAL_RESERVATION_CAPACITY == PHYSMEM_MAX_RESERVATIONS &&
    IPC_MEMORY_PAGE_BYTES == PAGE_SIZE, "Memory wire geometry");

static const physmem_map_t *physical_map(void) {
  const physmem_map_t *p = physmem_get_map();
  return p && p->bank_count <= FDT_MAX_MEMORY_BANKS &&
      p->reservation_count <= PHYSMEM_MAX_RESERVATIONS ? p : NULL;
}

static void summary(unsigned char *reply) {
  const startup_observations_t *s = startup_observations_get();
  const fdt_memory_map_t *fdt = memory_information_fdt();
  const physmem_map_t *physical = physical_map();
  page_stats_t pages;
  bool page_valid = page_get_stats(&pages);
  uint64_t mapped = mmu_ram_mapped_bytes();
  memset(reply, 0, IPC_MEMORY_SUMMARY_SIZE);
  reply[0] = s->board_valid; reply[1] = s->installed_valid;
  reply[2] = s->arm_valid; reply[3] = s->uart_firmware_valid;
  reply[4] = s->uart_configured; reply[5] = mapped != 0;
  reply[6] = page_valid;
  obs_put32(reply + 8, s->board_revision);
  obs_put32(reply + 12, s->uart_firmware_hz);
  obs_put32(reply + 16, s->uart_configured_hz);
  obs_put32(reply + 20, !s->uart_configured ? IPC_MEMORY_UART_UNAVAILABLE :
      s->uart_firmware_valid ? IPC_MEMORY_UART_FIRMWARE : IPC_MEMORY_UART_FALLBACK);
  obs_put64(reply + 24, s->installed_bytes);
  obs_put64(reply + 32, s->arm_size);
  obs_put64(reply + 40, mapped);
  obs_put64(reply + 48, PAGE_SIZE);
  if (page_valid) {
    obs_put64(reply + 56, pages.total_pages);
    obs_put64(reply + 64, pages.reserved_pages);
    obs_put64(reply + 72, pages.allocated_pages);
    obs_put64(reply + 80, pages.free_pages);
  }
  user_space_accounting_t user;
  bool user_valid=user_space_get_accounting(&user);
  reply[136]=user_valid;
  obs_put64(reply+144,(uintptr_t)__image_phys_end-(uintptr_t)__image_phys_start);
  obs_put64(reply+152,(uintptr_t)__application_storage_end-(uintptr_t)__application_storage_start);
  obs_put64(reply+160,user.metadata_bytes);
  if (user_valid) {
    obs_put64(reply+168,user.pages);obs_put64(reply+176,user.live_pages);
    obs_put64(reply+184,user.retained_pages);obs_put64(reply+192,user.quarantined_pages);
    obs_put64(reply+200,user.unadmitted_pages);
  }
  reply[88] = fdt != NULL; reply[89] = physical != NULL;
  if (fdt) {
    obs_put32(reply + 96, fdt->bank_count);
    obs_put32(reply + 100, fdt->reservation_count);
    obs_put32(reply + 104, fdt->address_cells);
    obs_put32(reply + 108, fdt->size_cells);
    obs_put64(reply + 128, memory_information_fdt_bytes());
  }
  if (physical) {
    obs_put32(reply + 112, physical->bank_count);
    obs_put32(reply + 116, physical->reservation_count);
    obs_put64(reply + 120, physical->described_ram_bytes);
  }
}

static uint32_t physical_kind(physmem_reservation_kind_t kind) {
  switch (kind) {
    case PHYSMEM_RESERVED_FDT_HEADER: return IPC_MEMORY_KIND_FDT_HEADER;
    case PHYSMEM_RESERVED_FDT_NODE: return IPC_MEMORY_KIND_FDT_NODE;
    case PHYSMEM_RESERVED_KERNEL: return IPC_MEMORY_KIND_KERNEL;
    case PHYSMEM_RESERVED_FDT_ORIGINAL: return IPC_MEMORY_KIND_ORIGINAL_FDT;
    case PHYSMEM_RESERVED_LOW_PAGE: return IPC_MEMORY_KIND_LOW_PAGE;
  }
  return UINT32_MAX;
}

ipc_result_t ipc_memory(unsigned int sender, uint64_t operation,
    const unsigned char *request, size_t length, unsigned char *reply,
    size_t capacity) {
  bool restricted=operation!=IPC_MEMORY_SUMMARY &&
      operation<=IPC_MEMORY_PHYSICAL_RESERVATION;
  if (restricted ?
      !application_authority_authorized(APPLICATION_GRANT_OBSERVATION,sender) :
      !el0_context_application_claim(sender,NULL))
    return (ipc_result_t){SYSCALL_EACCES, 0};
  if (operation > IPC_MEMORY_PHYSICAL_RESERVATION)
    return (ipc_result_t){SYSCALL_ENOSYS, 0};
  bool indexed = operation >= IPC_MEMORY_FDT_BANK;
  if (length != (indexed ? IPC_MEMORY_INDEX_SIZE : 0) ||
      (indexed && (!request || obs_get32(request + 4))))
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  size_t size = operation == IPC_MEMORY_SUMMARY ? IPC_MEMORY_SUMMARY_SIZE :
      operation == IPC_MEMORY_STARTUP_ADDRESS ? IPC_MEMORY_ADDRESS_SIZE :
      IPC_MEMORY_RECORD_SIZE;
  if (capacity < size)
    return (ipc_result_t){SYSCALL_ENOBUFS, 0};
  if (operation == IPC_MEMORY_SUMMARY) {
    summary(reply);
    return (ipc_result_t){SYSCALL_OK, size};
  }
  if (operation == IPC_MEMORY_STARTUP_ADDRESS) {
    const startup_observations_t *s = startup_observations_get();
    memset(reply, 0, size);
    reply[0] = s->arm_valid;
    obs_put64(reply + 8, s->arm_base);
    return (ipc_result_t){SYSCALL_OK, size};
  }
  uint32_t index = obs_get32(request);
  bool firmware = operation == IPC_MEMORY_FDT_BANK ||
      operation == IPC_MEMORY_FDT_RESERVATION;
  bool bank = operation == IPC_MEMORY_FDT_BANK ||
      operation == IPC_MEMORY_PHYSICAL_BANK;
  uint32_t limit = bank ? FDT_MAX_MEMORY_BANKS : firmware ?
      FDT_MAX_RESERVATIONS : PHYSMEM_MAX_RESERVATIONS;
  if (index > limit)
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  const fdt_memory_map_t *fdt = firmware ? memory_information_fdt() : NULL;
  const physmem_map_t *p = firmware ? NULL : physical_map();
  bool available = firmware ? fdt != NULL : p != NULL;
  uint32_t count = !available ? 0 : firmware ?
      (bank ? fdt->bank_count : fdt->reservation_count) :
      (bank ? p->bank_count : p->reservation_count);
  if (available && index > count)
    return (ipc_result_t){SYSCALL_EINVAL, 0};
  uint32_t result = !available ? IPC_MEMORY_RECORD_UNAVAILABLE :
      index == count ? IPC_MEMORY_RECORD_END : IPC_MEMORY_RECORD_PRESENT;
  uint64_t address = 0, bytes = 0;
  uint32_t kind = 0;
  if (result == IPC_MEMORY_RECORD_PRESENT) {
    if (bank) {
      fdt_memory_range_t range = firmware ? fdt->banks[index] : p->banks[index];
      address = range.address; bytes = range.size;
    } else if (firmware) {
      fdt_reservation_t r = fdt->reservations[index];
      address = r.range.address; bytes = r.range.size;
      kind = r.kind == FDT_RESERVE_HEADER ? IPC_MEMORY_KIND_FDT_HEADER :
          r.kind == FDT_RESERVE_NODE ? IPC_MEMORY_KIND_FDT_NODE : UINT32_MAX;
    } else {
      physmem_reservation_t r = p->reservations[index];
      address = r.address; bytes = r.size; kind = physical_kind(r.kind);
    }
  }
  if (result == IPC_MEMORY_RECORD_PRESENT &&
      (kind == UINT32_MAX || !bytes || bytes > UINT64_MAX - address)) {
    result = IPC_MEMORY_RECORD_UNAVAILABLE;
    kind = 0; address = 0; bytes = 0;
  }
  memset(reply, 0, size);
  obs_put32(reply, result); obs_put32(reply + 4, index); obs_put32(reply + 8, kind);
  obs_put64(reply + 16, address); obs_put64(reply + 24, bytes);
  return (ipc_result_t){SYSCALL_OK, size};
}
