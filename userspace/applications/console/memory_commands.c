#include "memory_commands.h"
#include "presentation.h"
#include "args.h"
#include <orgos/memory.h>

static console_command_result_t error(console_command_output_t output,
    orgos_memory_call_t call) {
  return message(output, call.bad_reply ? "Memory service: malformed reply.\r\n" :
      call.status == SYSCALL_EACCES ?
      "Detailed physical observations restricted (memory-observe grant required).\r\n" :
      call.status == SYSCALL_ENOENT || call.status == SYSCALL_ENOSYS ?
      "Memory service unavailable.\r\n" : "Memory query failed.\r\n");
}

static bool bytes(console_command_output_t output, const char *label,
    bool valid, uint64_t value) {
  return valid ? formatted(output, "  %s: %llu MiB (%llu bytes)\r\n", label,
      (unsigned long long)(value >> 20), (unsigned long long)value) :
      formatted(output, "  %s: unavailable\r\n", label);
}

static console_command_result_t pages(console_command_output_t output,
    const orgos_memory_summary_t *s) {
  if (!formatted(output, "Live physical page allocator:\r\n"
          "  Page size       : %llu bytes\r\n", (unsigned long long)s->page_size))
    return COMMAND_OUTPUT_ERROR;
  if (!s->allocator_valid)
    return message(output, "  Statistics unavailable.\r\n");
  if (!formatted(output, "  Total pages     : %llu\r\n"
          "  Reserved pages  : %llu\r\n  Allocated pages : %llu\r\n"
          "  Free pages      : %llu\r\n", (unsigned long long)s->total_pages,
          (unsigned long long)s->reserved_pages,
          (unsigned long long)s->allocated_pages,
          (unsigned long long)s->free_pages))
    return COMMAND_OUTPUT_ERROR;
  if (!formatted(output,"  Permanent kernel reservation: %llu bytes\r\n"
      "  Shared image storage (subset): %llu bytes\r\n"
      "  Fixed process/factory metadata (subset): %llu bytes\r\n",
      (unsigned long long)s->permanent_bytes,(unsigned long long)s->image_storage_bytes,
      (unsigned long long)s->process_metadata_bytes)) return COMMAND_OUTPUT_ERROR;
  if (!s->user_accounting_valid)
    return message(output,"  User allocation accounting unavailable.\r\n");
  return formatted(output,"  User pages (allocated subset): %llu\r\n"
      "    Live processes: %llu; retained: %llu; quarantined: %llu; unadmitted: %llu\r\n",
      (unsigned long long)s->user_pages,(unsigned long long)s->live_process_pages,
      (unsigned long long)s->retained_process_pages,(unsigned long long)s->quarantined_user_pages,
      (unsigned long long)s->unadmitted_user_pages) ? COMMAND_CONTINUE : COMMAND_OUTPUT_ERROR;
}

console_command_result_t console_memory(const char *args,
    console_command_output_t output) {
  if (!console_arg_end(args))
    return message(output, "Usage: memory\r\n");
  orgos_memory_summary_result_t r = orgos_memory_get_summary();
  if (r.call.status)
    return error(output, r.call);
  const orgos_memory_summary_t *s = &r.info;
  if (!text(output, "Cached startup firmware observations:\r\n"))
    return COMMAND_OUTPUT_ERROR;
  if (s->board_valid) {
    if (!formatted(output, "  Board revision : 0x%08x\r\n",
        (unsigned int)s->board_revision))
      return COMMAND_OUTPUT_ERROR;
    if (s->board_revision & (1U << 23)) {
      unsigned int model = (s->board_revision >> 4) & 0xffU;
      unsigned int processor = (s->board_revision >> 12) & 15U;
      if (!(model == 0x11U ? text(output, "  Board model    : Raspberry Pi 4 Model B\r\n") :
            formatted(output, "  Board model    : Type 0x%02x\r\n", model)) ||
          !(processor == 3U ? text(output, "  Processor      : BCM2711\r\n") :
            formatted(output, "  Processor      : Code %u\r\n", processor)))
        return COMMAND_OUTPUT_ERROR;
    } else if (!text(output, "  Revision encoding unrecognised.\r\n")) {
      return COMMAND_OUTPUT_ERROR;
    }
  } else if (!text(output, "  Board revision : unavailable\r\n")) {
    return COMMAND_OUTPUT_ERROR;
  }
  if (!bytes(output, "Installed RAM (revision estimate)",
          s->installed_valid, s->installed_bytes))
    return COMMAND_OUTPUT_ERROR;
  if (!(s->uart_firmware_valid ? formatted(output, "  Firmware UART clock: %u Hz\r\n",
          (unsigned int)s->uart_firmware_hz) :
          text(output, "  Firmware UART clock: unavailable\r\n")))
    return COMMAND_OUTPUT_ERROR;
  if (!(s->uart_configured ? formatted(output,
          "  Configured UART divisor clock input: %u Hz (%s)\r\n",
          (unsigned int)s->uart_configured_hz,
          s->uart_source == IPC_MEMORY_UART_FIRMWARE ?
          "startup firmware value" : "fallback assumption") :
          text(output, "  UART configuration unavailable.\r\n")))
    return COMMAND_OUTPUT_ERROR;
  if (!bytes(output, "Firmware ARM allocation (startup)", s->arm_valid, s->arm_size) ||
      !bytes(output, "Mapped RAM (MMU, all banks)", s->mapped_valid, s->mapped_bytes))
    return COMMAND_OUTPUT_ERROR;
  orgos_memory_address_result_t address = orgos_memory_get_startup_address();
  if (address.call.status) {
    console_command_result_t result = error(output, address.call);
    if (result != COMMAND_CONTINUE)
      return result;
  } else if (address.valid != s->arm_valid ||
      address.base > UINT64_MAX - s->arm_size) {
    return message(output, "Inconsistent startup address reply.\r\n");
  } else if (address.valid) {
    if (!formatted(output, "  Startup ARM base/end: 0x%016llx - 0x%016llx (exclusive)\r\n",
        (unsigned long long)address.base,
        (unsigned long long)(address.base + s->arm_size)))
      return COMMAND_OUTPUT_ERROR;
  } else if (!text(output, "  Startup ARM addresses: unavailable\r\n")) {
    return COMMAND_OUTPUT_ERROR;
  }
  return pages(output, s);
}

static const char *origin(uint32_t kind) {
  switch (kind) {
    case IPC_MEMORY_KIND_BANK: return "RAM bank";
    case IPC_MEMORY_KIND_FDT_HEADER: return "FDT header";
    case IPC_MEMORY_KIND_FDT_NODE: return "/reserved-memory";
    case IPC_MEMORY_KIND_KERNEL: return "OrgOS kernel";
    case IPC_MEMORY_KIND_ORIGINAL_FDT: return "Original FDT";
    case IPC_MEMORY_KIND_LOW_PAGE: return "Low memory page";
  }
  return "Unknown";
}

typedef orgos_memory_record_result_t (*record_getter_t)(uint32_t);
static console_command_result_t inventory(console_command_output_t output,
    record_getter_t get, uint32_t count, const char *name, bool *complete) {
  *complete = false;
  if (!formatted(output, "%s:\r\n", name))
    return COMMAND_OUTPUT_ERROR;
  // Validated counts are bounded by the public static capacities. Query END
  // as well; each record IPC and staged output supplies normal suspensions.
  for (uint32_t i = 0; i <= count; i++) {
    orgos_memory_record_result_t r = get(i);
    if (r.call.status)
      return error(output, r.call);
    if (r.record.state == IPC_MEMORY_RECORD_UNAVAILABLE)
      return message(output, "  Inventory unavailable.\r\n");
    if (i == count) {
      *complete = r.record.state == IPC_MEMORY_RECORD_END;
      return message(output, r.record.state == IPC_MEMORY_RECORD_END ?
          "  End of inventory.\r\n" : "Inconsistent inventory end.\r\n");
    }
    if (r.record.state != IPC_MEMORY_RECORD_PRESENT)
      return message(output, "Unexpected inventory end.\r\n");
    if (!formatted(output, "  %u (%s): 0x%016llx - 0x%016llx (exclusive), %llu bytes\r\n",
        (unsigned int)i, origin(r.record.kind), (unsigned long long)r.record.base,
        (unsigned long long)(r.record.base + r.record.size),
        (unsigned long long)r.record.size))
      return COMMAND_OUTPUT_ERROR;
  }
  return COMMAND_CONTINUE;
}

static console_command_result_t map(console_command_output_t output, bool fdt) {
  orgos_memory_summary_result_t r = orgos_memory_get_summary();
  if (r.call.status)
    return error(output, r.call);
  const orgos_memory_summary_t *s = &r.info;
  if (!(fdt ? s->fdt_valid : s->physical_valid))
    return message(output, "Memory inventory unavailable.\r\n");
  if (!text(output, fdt ? "Firmware-described Device Tree memory:\r\n" :
          "Processed OrgOS physical inventory:\r\n") ||
      !bytes(output, "Described RAM", true, fdt ? s->fdt_bytes : s->physical_bytes) ||
      !formatted(output, "  Banks/reservations: %u/%u\r\n",
          (unsigned int)(fdt ? s->fdt_banks : s->physical_banks),
          (unsigned int)(fdt ? s->fdt_reservations : s->physical_reservations)))
    return COMMAND_OUTPUT_ERROR;
  if (fdt && !formatted(output, "  Root address/size cells: %u/%u\r\n",
      (unsigned int)s->address_cells, (unsigned int)s->size_cells))
    return COMMAND_OUTPUT_ERROR;
  bool complete;
  console_command_result_t result = inventory(output, fdt ?
      orgos_memory_get_fdt_bank : orgos_memory_get_physical_bank,
      fdt ? s->fdt_banks : s->physical_banks, "RAM banks", &complete);
  if (result != COMMAND_CONTINUE || !complete)
    return result;
  result = inventory(output, fdt ? orgos_memory_get_fdt_reservation :
      orgos_memory_get_physical_reservation,
      fdt ? s->fdt_reservations : s->physical_reservations,
      "Reservation records", &complete);
  if (result != COMMAND_CONTINUE || !complete)
    return result;
  return message(output,
      "Inventory records may overlap or lie outside RAM; use page for allocator counts.\r\n");
}

console_command_result_t console_fdt_memory(const char *args,
    console_command_output_t output) {
  return console_arg_command(&args, "memory") ? map(output, true) :
      message(output, "Usage: fdt memory\r\n");
}
console_command_result_t console_physmem(const char *args,
    console_command_output_t output) {
  return console_arg_end(args) ? map(output, false) : message(output, "Usage: physmem\r\n");
}
console_command_result_t console_page(const char *args,
    console_command_output_t output) {
  if (!console_arg_end(args))
    return message(output, "Usage: page (development tests remain at EL1)\r\n");
  orgos_memory_summary_result_t r = orgos_memory_get_summary();
  return r.call.status ? error(output, r.call) : pages(output, &r.info);
}
