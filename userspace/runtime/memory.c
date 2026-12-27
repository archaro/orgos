#include <orgos/memory.h>
#include <orgos/ipc.h>

static uint32_t get32(const unsigned char *p) {
  uint32_t value = 0;
  for (unsigned int i = 0; i < 4; i++) value |= (uint32_t)p[i] << (i * 8U);
  return value;
}
static uint64_t get64(const unsigned char *p) {
  uint64_t value = 0;
  for (unsigned int i = 0; i < 8; i++) value |= (uint64_t)p[i] << (i * 8U);
  return value;
}
static bool zero(const unsigned char *p, size_t length) {
  for (size_t i = 0; i < length; i++) if (p[i]) return false;
  return true;
}
static orgos_memory_call_t bad(void) {
  return (orgos_memory_call_t){SYSCALL_EINVAL, true};
}
static orgos_memory_call_t checked(orgos_ipc_result_t r, size_t length) {
  if (r.status > SYSCALL_OK || r.status < SYSCALL_ENOBUFS ||
      (r.status && r.length) || (!r.status && r.length != length))
    return bad();
  return (orgos_memory_call_t){r.status, false};
}

orgos_memory_summary_result_t orgos_memory_get_summary(void) {
  unsigned char reply[IPC_MEMORY_SUMMARY_SIZE];
  orgos_memory_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_MEMORY,
      IPC_MEMORY_SUMMARY, NULL, 0, reply, sizeof(reply)), sizeof(reply));
  if (call.status)
    return (orgos_memory_summary_result_t){.call = call};
  for (unsigned int i = 0; i < 7; i++)
    if (reply[i] > 1)
      return (orgos_memory_summary_result_t){.call = bad()};
  if (reply[88] > 1 || reply[89] > 1 || reply[7] || !zero(reply + 90, 6) || reply[136]>1 || !zero(reply+137,7))
    return (orgos_memory_summary_result_t){.call = bad()};
  orgos_memory_summary_t s = {
    .board_valid = reply[0], .installed_valid = reply[1],
    .arm_valid = reply[2], .uart_firmware_valid = reply[3],
    .uart_configured = reply[4], .mapped_valid = reply[5],
    .allocator_valid = reply[6], .fdt_valid = reply[88],
    .physical_valid = reply[89], .board_revision = get32(reply + 8),
    .uart_firmware_hz = get32(reply + 12), .uart_configured_hz = get32(reply + 16),
    .uart_source = get32(reply + 20), .installed_bytes = get64(reply + 24),
    .arm_size = get64(reply + 32), .mapped_bytes = get64(reply + 40),
    .page_size = get64(reply + 48), .total_pages = get64(reply + 56),
    .reserved_pages = get64(reply + 64), .allocated_pages = get64(reply + 72),
    .free_pages = get64(reply + 80), .fdt_banks = get32(reply + 96),
    .fdt_reservations = get32(reply + 100), .address_cells = get32(reply + 104),
    .size_cells = get32(reply + 108), .physical_banks = get32(reply + 112),
    .physical_reservations = get32(reply + 116),
    .physical_bytes = get64(reply + 120), .fdt_bytes = get64(reply + 128),
    .user_accounting_valid=reply[136],.permanent_bytes=get64(reply+144),
    .image_storage_bytes=get64(reply+152),.process_metadata_bytes=get64(reply+160),
    .user_pages=get64(reply+168),.live_process_pages=get64(reply+176),
    .retained_process_pages=get64(reply+184),.quarantined_user_pages=get64(reply+192),
    .unadmitted_user_pages=get64(reply+200)
  };
  bool invalid = (!s.board_valid && s.board_revision) ||
      (!s.installed_valid && s.installed_bytes) ||
      (s.installed_valid && (!s.board_valid || !s.installed_bytes)) ||
      (!s.arm_valid && s.arm_size) || (s.arm_valid && !s.arm_size) ||
      s.arm_size > UINT32_MAX ||
      (!s.uart_firmware_valid && s.uart_firmware_hz) ||
      (s.uart_firmware_valid && !s.uart_firmware_hz) ||
      (!s.uart_configured && (s.uart_configured_hz || s.uart_source)) ||
      (s.uart_configured && (!s.uart_configured_hz ||
        s.uart_source != (s.uart_firmware_valid ? IPC_MEMORY_UART_FIRMWARE :
          IPC_MEMORY_UART_FALLBACK))) ||
      (s.uart_configured && s.uart_firmware_valid &&
        s.uart_firmware_hz != s.uart_configured_hz) ||
      (!s.mapped_valid && s.mapped_bytes) ||
      (s.mapped_valid && !s.mapped_bytes) || s.page_size != IPC_MEMORY_PAGE_BYTES ||
      (!s.allocator_valid && (s.total_pages || s.reserved_pages ||
        s.allocated_pages || s.free_pages)) ||
      s.reserved_pages > s.total_pages ||
      s.allocated_pages > s.total_pages - s.reserved_pages ||
      s.free_pages != s.total_pages - s.reserved_pages - s.allocated_pages ||
      (!s.fdt_valid && (s.fdt_banks || s.fdt_reservations || s.address_cells ||
        s.size_cells || s.fdt_bytes)) ||
      (s.fdt_valid && (s.address_cells < 1 || s.address_cells > 2 ||
        s.size_cells < 1 || s.size_cells > 2)) ||
      (!s.physical_valid && (s.physical_banks || s.physical_reservations ||
        s.physical_bytes)) ||
      s.fdt_banks > IPC_MEMORY_BANK_CAPACITY ||
      s.fdt_reservations > IPC_MEMORY_FDT_RESERVATION_CAPACITY ||
      s.physical_banks > IPC_MEMORY_BANK_CAPACITY ||
      s.physical_reservations > IPC_MEMORY_PHYSICAL_RESERVATION_CAPACITY;
  uint64_t remainder=s.user_pages;
  const uint64_t categories[]={s.live_process_pages,s.retained_process_pages,
      s.quarantined_user_pages,s.unadmitted_user_pages};
  for (unsigned int n=0;n<4;n++) {
    if (categories[n]>remainder) invalid=true;
    else remainder-=categories[n];
  }
  invalid=invalid || remainder || !s.permanent_bytes ||
      s.permanent_bytes>IPC_MEMORY_KERNEL_CAPACITY || (s.permanent_bytes&4095) ||
      s.image_storage_bytes>s.permanent_bytes || s.process_metadata_bytes>s.permanent_bytes ||
      (!s.user_accounting_valid && s.user_pages) ||
      (s.allocator_valid && s.user_pages>s.allocated_pages);
  if (invalid)
    return (orgos_memory_summary_result_t){.call = bad()};
  return (orgos_memory_summary_result_t){.call = call, .info = s};
}

orgos_memory_address_result_t orgos_memory_get_startup_address(void) {
  unsigned char reply[IPC_MEMORY_ADDRESS_SIZE];
  orgos_memory_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_MEMORY,
      IPC_MEMORY_STARTUP_ADDRESS, NULL, 0, reply, sizeof(reply)), sizeof(reply));
  if (call.status)
    return (orgos_memory_address_result_t){.call = call};
  uint64_t base = get64(reply + 8);
  if (reply[0] > 1 || !zero(reply + 1, 7) || (!reply[0] && base) ||
      base > UINT32_MAX)
    return (orgos_memory_address_result_t){.call = bad()};
  return (orgos_memory_address_result_t){.call = call,
      .valid = reply[0] != 0, .base = base};
}

static orgos_memory_record_result_t record(uint64_t operation, uint32_t index) {
  unsigned char request[IPC_MEMORY_INDEX_SIZE] = {0};
  unsigned char reply[IPC_MEMORY_RECORD_SIZE];
  for (unsigned int i = 0; i < 4; i++) request[i] = index >> (i * 8U);
  orgos_memory_call_t call = checked(orgos_ipc_call(IPC_ENDPOINT_MEMORY,
      operation, request, sizeof(request), reply, sizeof(reply)), sizeof(reply));
  if (call.status)
    return (orgos_memory_record_result_t){.call = call};
  orgos_memory_record_t r = {.state = get32(reply), .index = get32(reply + 4),
    .kind = get32(reply + 8), .base = get64(reply + 16), .size = get64(reply + 24)};
  bool bank = operation == IPC_MEMORY_FDT_BANK ||
      operation == IPC_MEMORY_PHYSICAL_BANK;
  bool fdt = operation == IPC_MEMORY_FDT_RESERVATION;
  uint32_t limit = bank ? IPC_MEMORY_BANK_CAPACITY : fdt ?
      IPC_MEMORY_FDT_RESERVATION_CAPACITY : IPC_MEMORY_PHYSICAL_RESERVATION_CAPACITY;
  if (r.index != index || r.index > limit || get32(reply + 12) ||
      r.state > IPC_MEMORY_RECORD_UNAVAILABLE ||
      (r.state != IPC_MEMORY_RECORD_PRESENT && (r.kind || r.base || r.size)) ||
      (r.state == IPC_MEMORY_RECORD_PRESENT && (r.index >= limit || !r.size ||
       r.size > UINT64_MAX - r.base ||
       (bank ? r.kind != IPC_MEMORY_KIND_BANK :
        r.kind < IPC_MEMORY_KIND_FDT_HEADER ||
        r.kind > (fdt ? IPC_MEMORY_KIND_FDT_NODE : IPC_MEMORY_KIND_LOW_PAGE)))))
    return (orgos_memory_record_result_t){.call = bad()};
  return (orgos_memory_record_result_t){.call = call, .record = r};
}

orgos_memory_record_result_t orgos_memory_get_fdt_bank(uint32_t index) {
  return record(IPC_MEMORY_FDT_BANK, index);
}
orgos_memory_record_result_t orgos_memory_get_fdt_reservation(uint32_t index) {
  return record(IPC_MEMORY_FDT_RESERVATION, index);
}
orgos_memory_record_result_t orgos_memory_get_physical_bank(uint32_t index) {
  return record(IPC_MEMORY_PHYSICAL_BANK, index);
}
orgos_memory_record_result_t orgos_memory_get_physical_reservation(uint32_t index) {
  return record(IPC_MEMORY_PHYSICAL_RESERVATION, index);
}
