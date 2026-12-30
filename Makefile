# OrgOS - Raspberry Pi 4B, independently linked catalogue applications.
CROSS ?= aarch64-linux-gnu-
CC := $(CROSS)gcc
LD := $(CROSS)ld
OBJCOPY := $(CROSS)objcopy
PYTHON ?= python3
.DEFAULT_GOAL := all
.DELETE_ON_ERROR:

.PHONY: test test-sanitize
test:
	+$(PYTHON) tests/run.py

test-sanitize:
	+$(PYTHON) tests/run.py --sanitize

ifneq ($(origin APP),undefined)
$(error APP was removed; use CATALOG=console|diagnostic|both and BOOT=console|none)
endif
CATALOG ?= console
BOOT ?= console
FIRMWARE ?= production
ifneq ($(words $(value CATALOG)),1)
$(error CATALOG must select one allowlisted manifest)
endif
ifneq ($(filter $(value CATALOG),console diagnostic both),$(value CATALOG))
$(error Unsupported CATALOG)
endif
ifneq ($(words $(value BOOT)),1)
$(error BOOT must be console or none)
endif
ifneq ($(filter $(value BOOT),console none),$(value BOOT))
$(error Unsupported BOOT)
endif
ifneq ($(words $(value FIRMWARE)),1)
$(error FIRMWARE must be production or development)
endif
ifneq ($(filter $(value FIRMWARE),production development),$(value FIRMWARE))
$(error Unsupported FIRMWARE)
endif
DIAG ?= none
DIAG_CONTEXT ?= 0
DIAG_PORT ?= 0
DIAG_CABLE ?= 0
DIAG_PA ?= 0
DIAG_DURATION ?= 30000
# Restrict interpolated numeric arguments before any shell recipe.
digits_only = $(subst 9,,$(subst 8,,$(subst 7,,$(subst 6,,\
  $(subst 5,,$(subst 4,,$(subst 3,,$(subst 2,,\
  $(subst 1,,$(subst 0,,$(1)))))))))))
$(foreach v,DIAG_CONTEXT DIAG_PORT DIAG_CABLE DIAG_PA DIAG_DURATION,\
  $(if $(strip $(call digits_only,$(value $(v)))),\
    $(error $(v) must contain decimal digits only)))
SUPPORTED_DIAGNOSTICS := none page page-run el1-svc el0-serial contexts \
  context-fault context-cross context-alias mapping user-copy syscall \
  ipc ipc-integration space-factory processes staged multiprocess watchdog pcie-dma msi-software msi-physical \
  dma-owner dma-cache dma-edge dma-completion ep0-match ep0-late \
  ep0-recovery out-stop cancellation route-fault disable-fault noops \
  midi-out midi-wrap raw-out raw-in midi-in-stress midi-backpressure \
  exact-dma-in exact-dma-out foreground-profile console-peers console-fault \
  console-watchdog console-completion
ifneq ($(words $(value DIAG)),1)
$(error DIAG must select exactly one named procedure)
endif
ifneq ($(filter $(value DIAG),$(SUPPORTED_DIAGNOSTICS)),$(value DIAG))
$(error Unknown DIAG procedure)
endif

# Validate literal manifests before Make can expand their assignments.
MANIFEST_VALID := $(shell $(PYTHON) -B tools/application_manifest.py --catalogue $(CATALOG))
ifneq ($(MANIFEST_VALID),validated)
$(error Invalid application catalogue manifest)
endif
include userspace/catalogues.mk
IMAGES := $(CATALOGUE_$(CATALOG))
ifneq ($(filter-out console diagnostic,$(IMAGES)),)
$(error Invalid catalogue members)
endif
ifneq ($(words $(sort $(IMAGES))),$(words $(IMAGES)))
$(error Duplicate catalogue members)
endif
ifeq ($(BOOT),console)
ifeq ($(filter console,$(IMAGES)),)
$(error BOOT=console requires console membership)
endif
endif

DEVELOPMENT := $(if $(filter development,$(FIRMWARE)),1,0)
ifeq ($(FIRMWARE),production)
ifneq ($(DIAG):$(DIAG_CONTEXT):$(DIAG_PORT):$(DIAG_CABLE):$(DIAG_PA):$(DIAG_DURATION),none:0:0:0:0:30000)
$(error Diagnostic selection requires FIRMWARE=development)
endif
endif
BUILD_DIR := obj/$(FIRMWARE)/$(CATALOG)-$(BOOT)
OBJ_DIR := $(BUILD_DIR)/kernel
COMMAND_DIR := $(BUILD_DIR)/commands
TARGET := kernel8.img
ELF := $(BUILD_DIR)/kernel8.elf
PROFILE_IMAGE := $(BUILD_DIR)/kernel8.img
CONFIG := $(BUILD_DIR)/configuration.json
BUILD_HEADER := $(BUILD_DIR)/application.build.h
CATALOGUE_PRODUCTS := $(BUILD_DIR)/application.catalogue.inc \
  $(BUILD_DIR)/catalogue.payload.ld $(BUILD_DIR)/catalogue.assert.ld \
  $(BUILD_DIR)/catalogue.receipt.json
KERNEL_SCRIPT := $(BUILD_DIR)/kernel.ld
SRC_DIR := src
C_SRCS := $(wildcard src/*.c) common/memory.c common/format.c
S_SRCS := $(wildcard src/*.S)
ifeq ($(FIRMWARE),development)
C_SRCS += $(wildcard src/development/*.c)
S_SRCS += $(wildcard src/development/*.S)
endif
C_OBJS := $(patsubst src/%.c,$(OBJ_DIR)/%.o,$(filter src/%,$(C_SRCS))) \
  $(OBJ_DIR)/common/memory.o $(OBJ_DIR)/common/format.o
S_OBJS := $(patsubst src/%.S,$(OBJ_DIR)/%.S.o,$(S_SRCS))
OBJS := $(S_OBJS) $(C_OBJS)
MEMORY_CFLAGS := -fno-tree-loop-distribute-patterns
ARCHFLAGS := -mcpu=cortex-a72

CFLAGS := \
  -std=gnu17 \
  -DORGOS_DEVELOPMENT=$(DEVELOPMENT) \
  -Isrc \
  $(ARCHFLAGS) \
  -ffreestanding \
  -fno-builtin \
  -fno-stack-protector \
  -fno-pic \
  -fno-pie \
  -nostdlib \
  -nostartfiles \
  -Wall -Wextra \
  -O2 \
  -mcmodel=large \
  -mgeneral-regs-only \
  -mstrict-align \
  -fstack-usage -MMD -MP

ASFLAGS := \
  -Isrc -DORGOS_DEVELOPMENT=$(DEVELOPMENT) \
  $(ARCHFLAGS) \
  -ffreestanding \
  -fno-pic \
  -fno-pie \
  -MMD -MP


CFLAGS += -I$(BUILD_DIR)
KERNEL_C_COMMAND := $(CC) $(CFLAGS)
KERNEL_MEMORY_COMMAND := $(KERNEL_C_COMMAND) $(MEMORY_CFLAGS)
KERNEL_AS_COMMAND := $(CC) $(ASFLAGS)
KERNEL_CPP_COMMAND := $(CC) -E -P -x c -DKERNEL_LINKER_SCRIPT \
  -DORGOS_DEVELOPMENT=$(DEVELOPMENT) -Isrc -I$(BUILD_DIR)
STAMP := $(PYTHON) tools/build_stamp.py
OBJCOPY_COMMAND := $(OBJCOPY) -O binary

.PHONY: all profile userspace userspace-check catalogue-checked publication-checked image-checked publish-force config-force command-force
all: $(TARGET)
profile: $(PROFILE_IMAGE) image-checked
# Publication is always gated by complete read-only catalogue revalidation.
$(TARGET): $(PROFILE_IMAGE) tools/publish_image.py publish-force | image-checked
	$(PYTHON) tools/publish_image.py $(PROFILE_IMAGE) $@
$(PROFILE_IMAGE): $(ELF) $(COMMAND_DIR)/objcopy | publication-checked
	$(OBJCOPY_COMMAND) $< $@.tmp
	$(PYTHON) tools/application_catalogue.py linked --build $(BUILD_DIR) --raw $@.tmp
	mv $@.tmp $@
$(ELF): $(OBJS) $(CATALOGUE_PRODUCTS) $(KERNEL_SCRIPT) $(COMMAND_DIR)/kernel-link | publication-checked
	$(KERNEL_LINK_COMMAND) -o $@.tmp
	$(PYTHON) tools/application_catalogue.py linked --build $(BUILD_DIR) --elf $@.tmp
	mv $@.tmp $@
$(OBJ_DIR)/%.o: src/%.c $(BUILD_HEADER) | $(OBJ_DIR)
	mkdir -p $(@D)
	$(KERNEL_C_COMMAND) -c $< -o $@
$(OBJ_DIR)/%.S.o: src/%.S | $(OBJ_DIR)
	mkdir -p $(@D)
	$(KERNEL_AS_COMMAND) -c $< -o $@
$(OBJ_DIR)/common/memory.o: common/memory.c $(BUILD_HEADER) | $(OBJ_DIR)
	mkdir -p $(@D)
	$(KERNEL_MEMORY_COMMAND) -c $< -o $@
$(OBJ_DIR)/common/format.o: common/format.c $(BUILD_HEADER) | $(OBJ_DIR)
	mkdir -p $(@D)
	$(KERNEL_C_COMMAND) -c $< -o $@
$(OBJ_DIR):
	mkdir -p $@/development $(COMMAND_DIR)
$(CONFIG) $(BUILD_HEADER) &: config-force tools/catalogue_config.py tools/application_manifest.py userspace/catalogues.mk $(wildcard userspace/applications/*/application.mk) | $(OBJ_DIR)
	$(PYTHON) tools/catalogue_config.py --catalogue $(CATALOG) --boot $(BOOT) \
	  --firmware $(FIRMWARE) --output $(BUILD_DIR)

# Capture each literal application manifest into its own namespace before
# reading the next. No object, command, flags or checked product is shared.
define capture_application
A_$1_INPUTS := $(USER_SOURCES) $(USER_SHARED_SOURCES) $(USER_RUNTIME_SOURCES)
A_$1_ENTRY := $(USER_ENTRY)
A_$1_OPT := $(USER_OPT)
A_$1_SECTIONS := $(USER_SECTION_FLAGS)
A_$1_LINK_FLAGS := $(USER_LINK_FLAGS)
endef
$(foreach image,$(IMAGES),$(eval include userspace/applications/$(image)/application.mk)$(eval $(call capture_application,$(image))))

ABI_NAMES := syscall_abi.h ipc_abi.h console_abi.h time_abi.h usb_abi.h \
  memory_abi.h evidence_abi.h system_abi.h observation_abi.h midi_abi.h
USER_BASE_FLAGS := -std=gnu17 $(ARCHFLAGS) -ffreestanding -fno-builtin \
  -fno-stack-protector -fno-pic -fno-pie -mgeneral-regs-only -mstrict-align \
  -mcmodel=small -Wall -Wextra -nostdinc -fno-unwind-tables \
  -fno-asynchronous-unwind-tables -fstack-usage -MD -MP
USER_AS_FLAGS := $(ARCHFLAGS) -ffreestanding -fno-pic -fno-pie \
  -mgeneral-regs-only -mstrict-align -nostdinc -MD -MP

define application_rules
A_$1_DIR := $(BUILD_DIR)/applications/$1
A_$1_OBJS := $$(addprefix $$(A_$1_DIR)/,$$(patsubst userspace/%,%,$$(A_$1_INPUTS)))
A_$1_OBJS := $$(A_$1_OBJS:.S=.S.o)
A_$1_OBJS := $$(A_$1_OBJS:.c=.o)
A_$1_DEPS := $$(A_$1_OBJS:.o=.d)
A_$1_HEADERS := $$(addprefix $$(A_$1_DIR)/include/,$$(ABI_NAMES))
A_$1_PRODUCTS := $$(addprefix $$(A_$1_DIR)/application.,elf bin json)
A_$1_EMBED := $$(A_$1_DIR)/application.embed.S $$(A_$1_DIR)/application.image.inc
A_$1_C := $(CC) $(USER_BASE_FLAGS) $$(A_$1_OPT) $$(A_$1_SECTIONS) -Iuserspace/include -I$$(A_$1_DIR)/include
A_$1_MEMORY := $$(A_$1_C) $(MEMORY_CFLAGS)
A_$1_AS := $(CC) $(USER_AS_FLAGS) -Iuserspace/include -I$$(A_$1_DIR)/include
A_$1_CPP := $(CC) -E -P -x c -include src/el0_layout.h -DAPPLICATION_ENTRY=$$(A_$1_ENTRY)
A_$1_LD := $(LD) -T $$(A_$1_DIR)/application.ld --orphan-handling=error --build-id=none -z max-page-size=4096 $$(A_$1_LINK_FLAGS) $$(A_$1_OBJS) -Map=$$(A_$1_DIR)/application.map
A_$1_STAMPS := $$(addprefix $$(A_$1_DIR)/commands/,c memory as cpp link)
A_$1_CHECK := $(PYTHON) tools/user_image.py --application $1 --elf $$(A_$1_DIR)/application.unchecked.elf --layout $$(A_$1_DIR)/application.ld --output $$(A_$1_DIR) --kernel-output $(OBJ_DIR) --entry $$(A_$1_ENTRY) --objects $$(A_$1_OBJS) --dependencies $$(A_$1_DEPS) --commands $$(A_$1_STAMPS)
$$(A_$1_DIR):
	mkdir -p $$@/commands
$$(A_$1_DIR)/application.build: $(CONFIG)
	@test -f $$@
$$(A_$1_DIR)/%.o: userspace/%.c $$(A_$1_HEADERS) $$(A_$1_DIR)/application.build | $$(A_$1_DIR)
	mkdir -p $$(@D)
	$$(A_$1_C) -c $$< -o $$@
	$(PYTHON) tools/application_compile.py --object $$@ --dependency $$(@:.o=.d) --stamp $$(A_$1_DIR)/commands/c
$$(A_$1_DIR)/%.S.o: userspace/%.S $$(A_$1_HEADERS) $$(A_$1_DIR)/application.build | $$(A_$1_DIR)
	mkdir -p $$(@D)
	$$(A_$1_AS) -c $$< -o $$@
	$(PYTHON) tools/application_compile.py --object $$@ --dependency $$(@:.o=.d) --stamp $$(A_$1_DIR)/commands/as
$$(A_$1_DIR)/common/memory.o: common/memory.c $$(A_$1_HEADERS) $$(A_$1_DIR)/application.build | $$(A_$1_DIR)
	mkdir -p $$(@D)
	$$(A_$1_MEMORY) -c $$< -o $$@
	$(PYTHON) tools/application_compile.py --object $$@ --dependency $$(@:.o=.d) --stamp $$(A_$1_DIR)/commands/memory
$$(A_$1_DIR)/common/format.o: common/format.c $$(A_$1_HEADERS) $$(A_$1_DIR)/application.build | $$(A_$1_DIR)
	mkdir -p $$(@D)
	$$(A_$1_C) -c $$< -o $$@
	$(PYTHON) tools/application_compile.py --object $$@ --dependency $$(@:.o=.d) --stamp $$(A_$1_DIR)/commands/c
$$(A_$1_HEADERS): $$(A_$1_DIR)/include/%.h: src/%.h | $$(A_$1_DIR)
	mkdir -p $$(@D)
	cp $$< $$@
$$(A_$1_DIR)/application.ld: userspace/application.ld.S src/el0_layout.h $$(A_$1_DIR)/application.build $$(A_$1_DIR)/commands/cpp
	$$(A_$1_CPP) $$< -o $$@
$$(A_$1_DIR)/application.unchecked.elf: $$(A_$1_OBJS) $$(A_$1_DIR)/application.ld $$(A_$1_DIR)/commands/link
	$$(A_$1_LD) -o $$@.tmp
	mv $$@.tmp $$@
$$(A_$1_PRODUCTS) &: $$(A_$1_DIR)/application.unchecked.elf tools/user_image.py tools/application_manifest.py $$(A_$1_DIR)/application.build $$(A_$1_STAMPS)
	$$(A_$1_CHECK) --mode package --objcopy $(OBJCOPY)
.PHONY: check-$1
check-$1: $$(A_$1_PRODUCTS)
	$$(A_$1_CHECK) --mode check
$$(A_$1_EMBED) &: $$(A_$1_PRODUCTS) tools/user_image.py | check-$1
	$$(A_$1_CHECK) --mode embed
$(OBJ_DIR)/application.$1.o: $$(A_$1_DIR)/application.embed.S $$(A_$1_PRODUCTS) $(COMMAND_DIR)/kernel-as | check-$1
	$(KERNEL_AS_COMMAND) -c $$< -o $$@
$$(A_$1_DIR)/commands/c: command-force tools/build_stamp.py | $$(A_$1_DIR)
	$(STAMP) $$@ $$(A_$1_C)
$$(A_$1_DIR)/commands/memory: command-force tools/build_stamp.py | $$(A_$1_DIR)
	$(STAMP) $$@ $$(A_$1_MEMORY)
$$(A_$1_DIR)/commands/as: command-force tools/build_stamp.py | $$(A_$1_DIR)
	$(STAMP) $$@ $$(A_$1_AS)
$$(A_$1_DIR)/commands/cpp: command-force tools/build_stamp.py | $$(A_$1_DIR)
	$(STAMP) $$@ $$(A_$1_CPP)
$$(A_$1_DIR)/commands/link: command-force tools/build_stamp.py | $$(A_$1_DIR)
	$(STAMP) $$@ $$(A_$1_LD)
$$(filter-out %.S.o $$(A_$1_DIR)/common/memory.o,$$(A_$1_OBJS)): $$(A_$1_DIR)/commands/c
$$(A_$1_DIR)/common/memory.o: $$(A_$1_DIR)/commands/memory
$$(filter %.S.o,$$(A_$1_OBJS)): $$(A_$1_DIR)/commands/as
endef
$(foreach image,$(IMAGES),$(eval $(call application_rules,$(image))))
APP_PRODUCTS := $(foreach image,$(IMAGES),$(A_$(image)_PRODUCTS))
APP_EMBED := $(foreach image,$(IMAGES),$(A_$(image)_EMBED))
APP_OBJS := $(addprefix $(OBJ_DIR)/application.,$(addsuffix .o,$(IMAGES)))
$(ELF): $(APP_OBJS)
KERNEL_LINK_COMMAND := $(LD) -L$(BUILD_DIR) -T $(KERNEL_SCRIPT) $(OBJS) $(APP_OBJS)
userspace: $(APP_PRODUCTS)
catalogue-checked: $(addprefix check-,$(IMAGES))
	$(PYTHON) tools/application_catalogue.py check --build $(BUILD_DIR)
image-checked: $(PROFILE_IMAGE)
	$(PYTHON) tools/application_catalogue.py linked --build $(BUILD_DIR) --raw $(PROFILE_IMAGE)
publication-checked: $(CATALOGUE_PRODUCTS) $(APP_OBJS)
	$(PYTHON) tools/application_catalogue.py check --build $(BUILD_DIR) --embedded
# Read-only: never rebuild/repackage a stale selected member to make it pass.
userspace-check:
	$(foreach image,$(IMAGES),$(A_$(image)_CHECK) --mode check &&) true
	$(PYTHON) tools/application_catalogue.py check --build $(BUILD_DIR) --embedded
$(CATALOGUE_PRODUCTS) &: $(CONFIG) $(APP_EMBED) tools/application_catalogue.py | catalogue-checked
	$(PYTHON) tools/application_catalogue.py generate --build $(BUILD_DIR)
$(OBJ_DIR)/application_image.o: $(BUILD_DIR)/application.catalogue.inc | catalogue-checked
$(KERNEL_SCRIPT): link.ld src/kernel_image_layout.h src/memory_limits.h src/el0_layout.h src/process_limits.h $(CATALOGUE_PRODUCTS) $(COMMAND_DIR)/kernel-cpp
	$(KERNEL_CPP_COMMAND) $< -o $@

$(COMMAND_DIR)/kernel-c: command-force tools/build_stamp.py | $(OBJ_DIR)
	$(STAMP) $@ $(KERNEL_C_COMMAND)
$(COMMAND_DIR)/kernel-memory: command-force tools/build_stamp.py | $(OBJ_DIR)
	$(STAMP) $@ $(KERNEL_MEMORY_COMMAND)
$(COMMAND_DIR)/kernel-as: command-force tools/build_stamp.py | $(OBJ_DIR)
	$(STAMP) $@ $(KERNEL_AS_COMMAND)
$(COMMAND_DIR)/kernel-link: command-force tools/build_stamp.py | $(OBJ_DIR)
	$(STAMP) $@ $(KERNEL_LINK_COMMAND)
$(COMMAND_DIR)/kernel-cpp: command-force tools/build_stamp.py | $(OBJ_DIR)
	$(STAMP) $@ $(KERNEL_CPP_COMMAND)
$(COMMAND_DIR)/objcopy: command-force tools/build_stamp.py | $(OBJ_DIR)
	$(STAMP) $@ $(OBJCOPY_COMMAND)
$(filter-out $(OBJ_DIR)/common/memory.o,$(C_OBJS)): $(COMMAND_DIR)/kernel-c
$(OBJ_DIR)/common/memory.o: $(COMMAND_DIR)/kernel-memory
$(S_OBJS): $(COMMAND_DIR)/kernel-as

.PHONY: clean
clean:
	rm -rf obj $(TARGET)
-include $(OBJS:.o=.d) $(foreach image,$(IMAGES),$(A_$(image)_DEPS))
ifeq ($(FIRMWARE),development)
DEVELOPMENT_HEADER := $(BUILD_DIR)/development_selection.h
$(DEVELOPMENT_HEADER): config-force tools/development_config.py $(CONFIG) | $(OBJ_DIR)
	$(PYTHON) tools/development_config.py --output $@ --catalogue $(CATALOG) --boot $(BOOT) \
	  --procedure $(DIAG) --context '$(DIAG_CONTEXT)' --port '$(DIAG_PORT)' \
	  --cable '$(DIAG_CABLE)' --pa '$(DIAG_PA)' --duration '$(DIAG_DURATION)'
$(C_OBJS): $(DEVELOPMENT_HEADER)
endif
