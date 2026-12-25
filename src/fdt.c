
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include "fdt.h"
#include "kernel_address.h"
#include "string.h"

#include "fdt_boot.h"

// Written by the bootstrap after clearing .bss.
uint64_t firmware_fdt_address;

static fdt_info_t current_fdt;
static bool fdt_valid;

// Permanent kernel-owned FDT storage.
// 4 KiB alignment will allow us to protect or
// remap this storage at page granularity later.
static uint8_t fdt_storage[FDT_STORAGE_CAPACITY] __attribute__((aligned(4096)));

static uint64_t original_fdt_address;
static bool fdt_relocated;

// Read a big-endian 32-bit integer from an FDT.
// Byte accesses also avoid alignment assumptions
// about the supplied firmware data.
static uint32_t read_be32(const volatile uint8_t *p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
         ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

// Verify that a section lies entirely within
// the advertised FDT blob.
static bool section_valid(uint32_t offset, uint32_t size, uint32_t total) {
  return offset <= total && size <= total - offset;
}

bool fdt_init(void) {
  fdt_valid = false;
  fdt_relocated = false;
  original_fdt_address = 0;

  uint64_t address = firmware_fdt_address;
  if (address == 0 || (address & 7U) != 0)
    return false;

  // The firmware supplies a physical address in low RAM.
  // Reject addresses in the BCM2711 peripheral
  // region or beyond the CPU's known physical
  // address capabilities.
  // The firmware pointer is trusted as a boot
  // input; without a memory map we cannot yet
  // prove every nonzero physical address is RAM.
  if (address > FDT_BOOT_LIMIT - FDT_HEADER_SIZE)
    return false;

  const volatile uint8_t *p = kernel_ram_pointer(address, FDT_HEADER_SIZE);

  if (!p) return false;

  if (read_be32(p + 0) != FDT_MAGIC)
    return false;

  uint32_t total = read_be32(p + 4);
  uint32_t structure = read_be32(p + 8);
  uint32_t strings = read_be32(p + 12);
  uint32_t reservations = read_be32(p + 16);
  uint32_t version = read_be32(p + 20);
  uint32_t compatible = read_be32(p + 24);
  uint32_t strings_size = read_be32(p + 32);
  uint32_t structure_size = read_be32(p + 36);

  if (total < FDT_HEADER_SIZE || total > FDT_MAX_SIZE)
    return false;

  // Do not allow a blob that crosses into the
  // peripheral address region.
  if ((uint64_t)total > FDT_BOOT_LIMIT - address)
    return false;

  // We support the version 17 header, compatible
  // with version 16, as used by modern firmware.
  if (version < 17 || compatible > 17)
    return false;

  if (!section_valid(structure, structure_size, total))
    return false;

  if (!section_valid(strings, strings_size, total))
    return false;

  if (!section_valid(reservations, 16, total))
    return false;

  current_fdt.address = address;
  current_fdt.total_size = total;
  current_fdt.version = version;
  current_fdt.last_compatible_version = compatible;
  current_fdt.structure_offset = structure;
  current_fdt.strings_offset = strings;
  current_fdt.reservations_offset = reservations;
  current_fdt.structure_size = structure_size;
  current_fdt.strings_size = strings_size;

  fdt_valid = true;
  return true;
}

bool fdt_get_info(fdt_info_t *info) {
  if (!fdt_valid || !info)
    return false;

  *info = current_fdt;
  return true;
}


// FDT structure tokens, as defined by the
// Flattened Device Tree specification.
#define FDT_BEGIN_NODE 1U
#define FDT_END_NODE   2U
#define FDT_PROP       3U
#define FDT_NOP        4U
#define FDT_END        9U

#define FDT_MAX_DEPTH 32U

// A pointer into the FDT's validated byte range.
// These are views, not copies.
typedef struct {
  const volatile uint8_t *data;
  uint32_t length;
} fdt_property_t;

static bool name_equals(const volatile uint8_t *name, uint32_t length, const char *expected) {
  uint32_t i = 0;

  while (expected[i]) {
    if (i >= length || name[i] != (uint8_t)expected[i])
      return false;
    i++;
  }
  return i == length;
}

static bool name_has_prefix(const volatile uint8_t *name, uint32_t length, const char *prefix) {
  uint32_t i = 0;

  while (prefix[i]) {
    if (i >= length || name[i] != (uint8_t)prefix[i])
      return false;
    i++;
  }
  return true;
}

// Locate the end of a NUL-terminated string
// inside a bounded region.
static bool string_length(const volatile uint8_t *p, uint32_t limit, uint32_t *length) {
  for (uint32_t i = 0; i < limit; i++) {
    if (p[i] == 0) {
      *length = i;
      return true;
    }
  }
  return false;
}

static bool advance_aligned(uint32_t *offset, uint32_t amount, uint32_t limit) {
  if (*offset > limit || amount > limit - *offset)
    return false;
  uint32_t next = *offset + amount;
  if (next > UINT32_MAX - 3U)
    return false;
  next = (next + 3U) & ~3U;
  if (next > limit)
    return false;
  *offset = next;
  return true;
}

// Decode one or two big-endian 32-bit cells.
// Addresses and sizes are at most 64 bits in
// the memory descriptions we support.
static bool decode_cells(const volatile uint8_t *data, unsigned int cells, uint64_t *value) {
  if (cells == 1U) {
    *value = read_be32(data);
    return true;
  }
  if (cells == 2U) {
    *value = ((uint64_t)read_be32(data) << 32) | read_be32(data + 4);
    return true;
  }
  return false;
}

// Add a RAM bank to the report.
// Reject zero-length entries, overflow and
// output-capacity exhaustion.
static bool add_bank(fdt_memory_map_t *map, uint64_t address, uint64_t size) {
  if (size == 0)
    return true;
  if (size > UINT64_MAX - address)
    return false;
  if (map->bank_count >= FDT_MAX_MEMORY_BANKS)
    return false;
  fdt_memory_range_t *range = &map->banks[map->bank_count++];
  range->address = address;
  range->size = size;
  return true;
}

static bool add_reservation(fdt_memory_map_t *map, uint64_t address, uint64_t size, fdt_reservation_kind_t kind) {
  if (size == 0)
    return true;
  if (size > UINT64_MAX - address)
    return false;
  if (map->reservation_count >= FDT_MAX_RESERVATIONS)
    return false;
  fdt_reservation_t *entry = &map->reservations[map->reservation_count++];
  entry->range.address = address;
  entry->range.size = size;
  entry->kind = kind;
  return true;
}

// Decode a reg property into one or more address
// and size pairs.
static bool parse_reg(fdt_memory_map_t *map, fdt_property_t property, uint32_t address_cells, uint32_t size_cells, bool reservation) {
  if (address_cells < 1 || address_cells > 2 ||
      size_cells < 1 || size_cells > 2)
    return false;

  uint32_t tuple_bytes = (address_cells + size_cells) * 4U;
  if (property.length % tuple_bytes != 0)
    return false;

  for (uint32_t offset = 0; offset < property.length; offset += tuple_bytes) {
    uint64_t address;
    uint64_t size;
    if (!decode_cells(property.data + offset, address_cells, &address))
      return false;
    if (!decode_cells( property.data + offset + address_cells * 4U, size_cells, &size))
      return false;
    if (reservation) {
      if (!add_reservation(map, address, size, FDT_RESERVE_NODE))
        return false;
    } else {
      if (!add_bank(map, address, size))
        return false;
    }
  }
  return true;
}

// Parse the FDT reservation table.
// Every entry contains two big-endian 64-bit
// integers: address and size.
// An all-zero entry terminates the table.
static uint64_t read_be64(const volatile uint8_t *p) {
  return ((uint64_t)read_be32(p) << 32) | read_be32(p + 4);
}

static bool parse_header_reservations( const volatile uint8_t *blob, const fdt_info_t *info, fdt_memory_map_t *map) {
  uint32_t offset = info->reservations_offset;
  uint32_t limit = info->structure_offset;

  if (info->reservations_offset >= limit)
    return false;

  bool terminated = false;

  while (section_valid(offset, 16U, limit)) {
    uint64_t address = read_be64(blob + offset);
    uint64_t size = read_be64(blob + offset + 8U);
    offset += 16U;
    if (address == 0 && size == 0) {
      terminated = true;
      break;
    }

    if (!add_reservation(map, address, size, FDT_RESERVE_HEADER))
      return false;
  }

  return terminated;
}

// Look up a property name in the strings block.
// Return false if the offset points outside the
// strings block or the string has no terminator.
static bool property_name(const volatile uint8_t *strings, uint32_t strings_size, uint32_t name_offset, const volatile uint8_t **name, uint32_t *length) {
  if (name_offset >= strings_size)
    return false;

  *name = strings + name_offset;

  return string_length(*name, strings_size - name_offset, length);
}

// Checked views into the relocated blob. Depth identifies the node for
// every item (root = 0), including the node being closed by END_NODE.
typedef struct {
  uint32_t token;
  unsigned int depth;
  fdt_property_t name;
  fdt_property_t value;
} fdt_item_t;

typedef enum { FDT_WALK_ITEM, FDT_WALK_DONE, FDT_WALK_ERROR } fdt_walk_status_t;
typedef struct {
  const volatile uint8_t *structure;
  const volatile uint8_t *strings;
  uint32_t structure_size, strings_size, offset;
  unsigned int depth;
  bool root_seen;
  fdt_walk_status_t status;
} fdt_walk_t;

// fdt_init has bounded both sections; the caller resolved the complete blob.
// Each interpretation pass starts its own cursor over the same owned bytes.
static fdt_walk_t structure_walk(const volatile uint8_t *blob) {
  return (fdt_walk_t){
    .structure = blob + current_fdt.structure_offset,
    .strings = blob + current_fdt.strings_offset,
    .structure_size = current_fdt.structure_size,
    .strings_size = current_fdt.strings_size,
    .status = FDT_WALK_ITEM
  };
}

// An error is terminal. DONE requires exactly one balanced root followed
// by FDT_END at the advertised structure boundary. Property ordering within
// a node retains the existing tolerance for properties after children.
static fdt_walk_status_t walk_next(fdt_walk_t *walk, fdt_item_t *item) {
  *item = (fdt_item_t){0};
  if (walk->status != FDT_WALK_ITEM)
    return walk->status;
  walk->status = FDT_WALK_ERROR;
  while (section_valid(walk->offset, 4U, walk->structure_size)) {
    uint32_t token = read_be32(walk->structure + walk->offset);
    walk->offset += 4U;
    item->token = token;
    if (token == FDT_BEGIN_NODE) {
      uint32_t length;
      if (walk->depth == FDT_MAX_DEPTH ||
          (!walk->depth && walk->root_seen) ||
          !string_length(walk->structure + walk->offset,
              walk->structure_size - walk->offset, &length))
        return FDT_WALK_ERROR;
      item->name = (fdt_property_t){walk->structure + walk->offset, length};
      if (!advance_aligned(&walk->offset, length + 1U, walk->structure_size))
        return FDT_WALK_ERROR;
      item->depth = walk->depth++;
      walk->root_seen = true;
    } else if (token == FDT_END_NODE) {
      if (!walk->depth)
        return FDT_WALK_ERROR;
      item->depth = --walk->depth;
    } else if (token == FDT_PROP) {
      if (!walk->depth ||
          !section_valid(walk->offset, 8U, walk->structure_size))
        return FDT_WALK_ERROR;
      uint32_t length = read_be32(walk->structure + walk->offset);
      uint32_t name_offset = read_be32(walk->structure + walk->offset + 4U);
      walk->offset += 8U;
      if (!section_valid(walk->offset, length, walk->structure_size) ||
          !property_name(walk->strings, walk->strings_size, name_offset,
              &item->name.data, &item->name.length))
        return FDT_WALK_ERROR;
      item->depth = walk->depth - 1U;
      item->value = (fdt_property_t){walk->structure + walk->offset, length};
      if (!advance_aligned(&walk->offset, length, walk->structure_size))
        return FDT_WALK_ERROR;
    } else if (token == FDT_NOP) {
      continue;
    } else if (token == FDT_END) {
      if (walk->depth || !walk->root_seen ||
          walk->offset != walk->structure_size)
        return FDT_WALK_ERROR;
      walk->status = FDT_WALK_DONE;
      return walk->status;
    } else {
      return FDT_WALK_ERROR;
    }
    walk->status = FDT_WALK_ITEM;
    return walk->status;
  }
  return FDT_WALK_ERROR;
}

// Keep the root prepass: existing inputs may place these properties after
// child nodes. Defaults and supported memory cell counts remain unchanged.
static bool read_root_cells(const volatile uint8_t *blob,
    uint32_t *address_cells, uint32_t *size_cells) {
  fdt_walk_t walk = structure_walk(blob);
  fdt_item_t item;
  *address_cells = 2U;
  *size_cells = 1U;
  while (walk_next(&walk, &item) == FDT_WALK_ITEM) {
    if (item.token != FDT_PROP || item.depth != 0U || item.value.length != 4U)
      continue;
    if (name_equals(item.name.data, item.name.length, "#address-cells"))
      *address_cells = read_be32(item.value.data);
    if (name_equals(item.name.data, item.name.length, "#size-cells"))
      *size_cells = read_be32(item.value.data);
  }
  return walk.status == FDT_WALK_DONE &&
      *address_cells >= 1U && *address_cells <= 2U &&
      *size_cells >= 1U && *size_cells <= 2U;
}

// Node classifications needed for memory discovery.
typedef enum {
  NODE_OTHER,
  NODE_MEMORY,
  NODE_RESERVED_ROOT,
  NODE_RESERVED_CHILD
} node_kind_t;

typedef struct {
  node_kind_t kind;
  uint32_t address_cells;
  uint32_t size_cells;
  fdt_property_t reg;
} node_state_t;

// Cell counts belong to the parent bus. A non-NULL property view marks
// presence independently of its length, including an empty reg property.
static bool parse_structure(const volatile uint8_t *blob,
    fdt_memory_map_t *map) {
  node_state_t stack[FDT_MAX_DEPTH];
  fdt_walk_t walk = structure_walk(blob);
  fdt_item_t item;
  while (walk_next(&walk, &item) == FDT_WALK_ITEM) {
    node_state_t *node = &stack[item.depth];
    if (item.token == FDT_BEGIN_NODE) {
      *node = (node_state_t){.address_cells = map->address_cells,
          .size_cells = map->size_cells};
      if (item.depth) {
        const node_state_t *parent = &stack[item.depth - 1U];
        node->address_cells = parent->address_cells;
        node->size_cells = parent->size_cells;
        if (item.depth == 1U &&
            (name_equals(item.name.data, item.name.length, "memory") ||
             name_has_prefix(item.name.data, item.name.length, "memory@")))
          node->kind = NODE_MEMORY;
        else if (item.depth == 1U &&
            name_equals(item.name.data, item.name.length, "reserved-memory"))
          node->kind = NODE_RESERVED_ROOT;
        else if (item.depth == 2U && parent->kind == NODE_RESERVED_ROOT)
          node->kind = NODE_RESERVED_CHILD;
      }
    } else if (item.token == FDT_END_NODE) {
      if (node->reg.data &&
          (node->kind == NODE_MEMORY || node->kind == NODE_RESERVED_CHILD)) {
        const node_state_t *parent = &stack[item.depth - 1U];
        if (!parse_reg(map, node->reg, parent->address_cells,
                parent->size_cells, node->kind == NODE_RESERVED_CHILD))
          return false;
      }
    } else if (item.token == FDT_PROP) {
      if (name_equals(item.name.data, item.name.length, "reg"))
        node->reg = item.value;
      if (item.value.length == 4U) {
        if (name_equals(item.name.data, item.name.length, "#address-cells"))
          node->address_cells = read_be32(item.value.data);
        if (name_equals(item.name.data, item.name.length, "#size-cells"))
          node->size_cells = read_be32(item.value.data);
      }
    }
  }
  return walk.status == FDT_WALK_DONE;
}

bool fdt_get_memory_map(fdt_memory_map_t *map) {
  if (!map)
    return false;
  memset(map, 0, sizeof(*map));
  if (!fdt_valid || !fdt_relocated)
    return false;
  // Only the relocated, kernel-owned blob supplies parsing views.
  const volatile uint8_t *blob = kernel_ram_pointer(
      current_fdt.address, current_fdt.total_size);
  if (blob && read_root_cells(blob, &map->address_cells, &map->size_cells) &&
      parse_header_reservations(blob, &current_fdt, map) &&
      parse_structure(blob, map))
    return true;
  // A failed parse never leaves a partial inventory available to the caller.
  memset(map, 0, sizeof(*map));
  return false;
}

uint64_t fdt_original_address(void) {
  return original_fdt_address;
}

bool fdt_relocate(void) {
  if (!fdt_valid)
    return false;

  if (fdt_relocated)
    return true;

  if (current_fdt.total_size > sizeof(fdt_storage))
    return false;

  uint64_t source_address = current_fdt.address;
  paddr_t destination_address;
  if (!kernel_pointer_physical(fdt_storage, sizeof(fdt_storage),
                               &destination_address)) return false;
  uint64_t length = current_fdt.total_size;

  // Refuse overlapping source and destination ranges.
  // Our copy operation is not intended to be memmove().
  if (source_address < destination_address + length &&
      destination_address < source_address + length)
    return false;

  const volatile uint8_t *source =
      (const volatile uint8_t *)kernel_ram_pointer(source_address, length);

  if (!source) return false;

  // Copy bytes explicitly.
  // The destination is high-linked; the source uses a checked RAM alias.
  for (uint32_t i = 0; i < current_fdt.total_size; i++)
    fdt_storage[i] = source[i];

  // Verify the copied bytes before adopting the new
  // address as our authoritative Device Tree.
  for (uint32_t i = 0; i < current_fdt.total_size; i++) {
    if (fdt_storage[i] != source[i])
      return false;
  }

  // Make our kernel-owned copy authoritative.
  // All existing FDT parsing functions refer to
  // current_fdt.address, so they will automatically
  // use the private copy from this point onward.
  original_fdt_address = source_address;
  current_fdt.address = destination_address;
  fdt_relocated = true;

  return true;
}

// Test whether a string-list property contains
// the requested compatible identifier.
static bool property_has_string(
    fdt_property_t property, const char *expected) {

  uint32_t offset = 0;

  while (offset < property.length) {
    uint32_t length;

    if (!string_length(property.data + offset,
            property.length - offset, &length))
      return false;

    if (name_equals(property.data + offset,
            length, expected))
      return true;

    offset += length + 1U;
  }

  return false;
}

// Decode a property as an array of 32-bit cells.
// FDT integers are stored in big-endian order.
static bool copy_property_cells(
    fdt_property_t property,
    uint32_t *output,
    unsigned int capacity,
    unsigned int *count) {

  if ((property.length & 3U) != 0)
    return false;

  unsigned int cells = property.length / 4U;

  if (cells > capacity)
    return false;

  for (unsigned int i = 0; i < cells; i++)
    output[i] = read_be32(property.data + i * 4U);

  *count = cells;
  return true;
}

static bool parse_pcie_dma(const volatile uint8_t *blob,
    fdt_pcie_dma_t *result) {
  // Cell interpretation remains local to this pass, independent of the
  // memory parser's more restrictive one/two-cell reg decoder.
  typedef struct {
    uint32_t address_cells;
    uint32_t size_cells;
    bool compatible;
    fdt_property_t dma;
    fdt_property_t scb;
  } dma_node_t;
  dma_node_t stack[FDT_MAX_DEPTH];
  fdt_walk_t walk = structure_walk(blob);
  fdt_item_t item;
  bool found = false;
  while (walk_next(&walk, &item) == FDT_WALK_ITEM) {
    // Preserve the first matching closed node, but validate all remaining
    // tokens before publishing success. Later matches cannot retarget it.
    if (found)
      continue;
    dma_node_t *node = &stack[item.depth];
    if (item.token == FDT_BEGIN_NODE) {
      *node = (dma_node_t){.address_cells = 2U, .size_cells = 1U};
      if (item.depth) {
        node->address_cells = stack[item.depth - 1U].address_cells;
        node->size_cells = stack[item.depth - 1U].size_cells;
      }
    } else if (item.token == FDT_PROP) {
      if (name_equals(item.name.data, item.name.length, "compatible")) {
        if (property_has_string(item.value, "brcm,bcm2711-pcie"))
          node->compatible = true;
      } else if (name_equals(item.name.data, item.name.length, "dma-ranges")) {
        node->dma = item.value;
      } else if (name_equals(item.name.data, item.name.length, "brcm,scb-sizes")) {
        node->scb = item.value;
      } else if (item.value.length == 4U &&
          name_equals(item.name.data, item.name.length, "#address-cells")) {
        node->address_cells = read_be32(item.value.data);
      } else if (item.value.length == 4U &&
          name_equals(item.name.data, item.name.length, "#size-cells")) {
        node->size_cells = read_be32(item.value.data);
      }
    } else if (item.token == FDT_END_NODE && node->compatible) {
      if (!node->dma.data || !item.depth)
        return false;
      result->child_address_cells = node->address_cells;
      result->parent_address_cells = stack[item.depth - 1U].address_cells;
      result->size_cells = node->size_cells;
      if (!copy_property_cells(node->dma, result->dma_cells,
              FDT_MAX_DMA_CELLS, &result->dma_cell_count) ||
          (node->scb.data && !copy_property_cells(node->scb, result->scb_cells,
              sizeof(result->scb_cells) / sizeof(result->scb_cells[0]),
              &result->scb_cell_count)))
        return false;
      found = true;
    }
  }
  return walk.status == FDT_WALK_DONE && found;
}

bool fdt_get_pcie_dma(fdt_pcie_dma_t *result) {
  if (!result)
    return false;
  memset(result, 0, sizeof(*result));
  if (!fdt_valid || !fdt_relocated)
    return false;
  const volatile uint8_t *blob = kernel_ram_pointer(
      current_fdt.address, current_fdt.total_size);
  if (blob && parse_pcie_dma(blob, result))
    return true;
  memset(result, 0, sizeof(*result));
  return false;
}
