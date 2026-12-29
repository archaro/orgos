// Production parser/relocation with modeled physical aliases; no Pi execution.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/fdt.c"

static unsigned char *firmware;
static size_t firmware_size;
static paddr_t source_pa = 0x100000, copy_pa = 0x300000;
static bool deny_source, deny_copy, deny_conversion, deny_full_source;
static unsigned int alias_calls, conversion_calls;

void *kernel_ram_pointer(paddr_t pa, size_t size) {
  alias_calls++;
  if (pa == source_pa && !deny_source && size <= firmware_size &&
      (!deny_full_source || size <= FDT_HEADER_SIZE))
    return firmware;
  if (pa == copy_pa && !deny_copy && size <= sizeof(fdt_storage))
    return fdt_storage;
  return NULL;
}

bool kernel_pointer_physical(const void *pointer, size_t size, paddr_t *pa) {
  conversion_calls++;
  if (deny_conversion || pointer != fdt_storage || size > sizeof(fdt_storage))
    return false;
  *pa = copy_pa;
  return true;
}

static void load(const char *path) {
  FILE *file = fopen(path, "rb");
  assert(file && !fseek(file, 0, SEEK_END));
  long length = ftell(file);
  assert(length >= 0 && !fseek(file, 0, SEEK_SET));
  free(firmware);
  firmware_size = (size_t)length;
  firmware = malloc(firmware_size ? firmware_size : 1);
  assert(firmware && fread(firmware, 1, firmware_size, file) == firmware_size);
  assert(!ferror(file) && !fclose(file));
  source_pa = 0x100000; copy_pa = 0x300000;
  deny_source = deny_copy = deny_conversion = deny_full_source = false;
}

static bool zero(const void *object, size_t size) {
  const unsigned char *bytes = object;
  for (size_t i = 0; i < size; i++) if (bytes[i]) return false;
  return true;
}

static bool memory_get(fdt_memory_map_t *map) {
  struct { uint64_t before; fdt_memory_map_t value; uint64_t after; } guarded;
  memset(&guarded, 0xa5, sizeof(guarded));
  bool valid = fdt_get_memory_map(&guarded.value);
  assert(guarded.before == UINT64_C(0xa5a5a5a5a5a5a5a5) &&
      guarded.after == UINT64_C(0xa5a5a5a5a5a5a5a5));
  if (!valid) assert(zero(&guarded.value, sizeof(guarded.value)));
  *map = guarded.value;
  return valid;
}

static bool dma_get(fdt_pcie_dma_t *dma) {
  struct { uint64_t before; fdt_pcie_dma_t value; uint64_t after; } guarded;
  memset(&guarded, 0xa5, sizeof(guarded));
  bool valid = fdt_get_pcie_dma(&guarded.value);
  assert(guarded.before == UINT64_C(0xa5a5a5a5a5a5a5a5) &&
      guarded.after == UINT64_C(0xa5a5a5a5a5a5a5a5));
  if (!valid) assert(zero(&guarded.value, sizeof(guarded.value)));
  *dma = guarded.value;
  return valid;
}

static bool complete_walk(void) {
  fdt_walk_t walk = structure_walk(fdt_storage);
  fdt_item_t item;
  unsigned int items = 0;
  while (walk_next(&walk, &item) == FDT_WALK_ITEM) {
    assert(item.depth < FDT_MAX_DEPTH);
    assert(++items <= current_fdt.structure_size / 4U);
  }
  fdt_walk_status_t status = walk.status;
  uint32_t offset = walk.offset;
  assert(status == FDT_WALK_DONE || status == FDT_WALK_ERROR);
  // Completion/error is terminal, without another source access or advance.
  assert(walk_next(&walk, &item) == status && walk.offset == offset);
  return status == FDT_WALK_DONE;
}

static void report(const char *path) {
  load(path);
  firmware_fdt_address = source_pa;
  bool initialized = fdt_init();
  fdt_memory_map_t map, again;
  fdt_pcie_dma_t dma, dma_again;
  assert(!memory_get(&map) && !dma_get(&dma)); // Relocation is mandatory.
  bool relocated = fdt_relocate();
  unsigned char *snapshot = NULL;
  if (relocated) {
    snapshot = malloc(current_fdt.total_size);
    assert(snapshot && current_fdt.address == copy_pa &&
        fdt_original_address() == source_pa);
    memcpy(snapshot, fdt_storage, current_fdt.total_size);
    assert(!memcmp(snapshot, firmware, current_fdt.total_size));
    // Subsequent getters must depend solely on the adopted private copy.
    memset(firmware, 0xcc, firmware_size);
  } else assert(!fdt_original_address());
  bool memory_valid = memory_get(&map), dma_valid = dma_get(&dma);
  bool walked = relocated && complete_walk();
  assert(memory_get(&again) == memory_valid && dma_get(&dma_again) == dma_valid);
  assert(!memcmp(&map, &again, sizeof(map)) && !memcmp(&dma, &dma_again, sizeof(dma)));
  if (snapshot) assert(!memcmp(snapshot, fdt_storage, current_fdt.total_size));
  free(snapshot);
  printf("{\"init\":%s,\"relocated\":%s,\"walk\":%s,\"memory\":",
      initialized ? "true" : "false", relocated ? "true" : "false",
      !relocated ? "null" : walked ? "true" : "false");
  if (!memory_valid) printf("null");
  else {
    printf("{\"cells\":[%u,%u],\"banks\":[", map.address_cells, map.size_cells);
    for (unsigned int i = 0; i < map.bank_count; i++)
      printf("%s[%llu,%llu]", i ? "," : "", (unsigned long long)map.banks[i].address,
          (unsigned long long)map.banks[i].size);
    printf("],\"reservations\":[");
    for (unsigned int i = 0; i < map.reservation_count; i++)
      printf("%s[%llu,%llu,%u]", i ? "," : "",
          (unsigned long long)map.reservations[i].range.address,
          (unsigned long long)map.reservations[i].range.size, map.reservations[i].kind);
    printf("]}");
  }
  printf(",\"dma\":");
  if (!dma_valid) printf("null");
  else {
    printf("{\"cells\":[%u,%u,%u],\"dma\":[", dma.child_address_cells,
        dma.parent_address_cells, dma.size_cells);
    for (unsigned int i = 0; i < dma.dma_cell_count; i++)
      printf("%s%u", i ? "," : "", dma.dma_cells[i]);
    printf("],\"scb\":[");
    for (unsigned int i = 0; i < dma.scb_cell_count; i++)
      printf("%s%u", i ? "," : "", dma.scb_cells[i]);
    printf("]}");
  }
  puts("}");
}

static void alias_boundaries(const char *valid_path) {
  load(valid_path);
  fdt_memory_map_t map;
  fdt_pcie_dma_t dma;
  const paddr_t denied_addresses[] = {0, 1, 0x100001,
    FDT_BOOT_LIMIT - FDT_HEADER_SIZE + 8U, UINT64_MAX - 7U};
  for (unsigned int i = 0; i < sizeof(denied_addresses)/sizeof(denied_addresses[0]); i++) {
    firmware_fdt_address = denied_addresses[i];
    unsigned int before = alias_calls;
    assert(!fdt_init() && alias_calls == before);
    assert(!memory_get(&map) && !dma_get(&dma));
  }
  firmware_fdt_address = source_pa;
  deny_source = true;assert(!fdt_init());deny_source = false;
  assert(fdt_init());
  deny_conversion = true;assert(!fdt_relocate());deny_conversion = false;
  assert(current_fdt.address == source_pa && !fdt_original_address());
  deny_full_source = true;assert(!fdt_relocate());deny_full_source = false;
  const paddr_t overlap[] = {source_pa, source_pa - 8U, source_pa + 8U};
  memset(fdt_storage, 0xa5, sizeof(fdt_storage));
  for (unsigned int i = 0; i < sizeof(overlap)/sizeof(overlap[0]); i++) {
    copy_pa = overlap[i];assert(!fdt_relocate());
    assert(!fdt_original_address() && current_fdt.address == source_pa);
    for (size_t j = 0; j < sizeof(fdt_storage); j++) assert(fdt_storage[j] == 0xa5);
  }
  copy_pa = 0x300000;
  assert(fdt_relocate());
  unsigned int reads = alias_calls, conversions = conversion_calls;
  deny_source = deny_conversion = true;
  assert(fdt_relocate() && reads == alias_calls && conversions == conversion_calls);
  deny_copy = true;
  assert(!memory_get(&map) && !dma_get(&dma));
  deny_copy = false;
  assert(memory_get(&map) && dma_get(&dma));
  assert(!fdt_get_memory_map(NULL) && !fdt_get_pcie_dma(NULL));
}

int main(int argc, char **argv) {
  assert(argc > 1);
  for (int i = 1; i < argc; i++) report(argv[i]);
  alias_boundaries(argv[1]);
  free(firmware);
  return 0;
}
