# OrgOS - Raspberry Pi 4B, AArch64

CROSS   ?= aarch64-linux-gnu-
CC      := $(CROSS)gcc
LD      := $(CROSS)ld
OBJCOPY := $(CROSS)objcopy
PYTHON  ?= python3

# Check the exact allowlist before expanding APP into any path or recipe.
APP ?= console
SUPPORTED_APPS := diagnostic console
ifneq ($(words $(value APP)),1)
$(error APP must select exactly one supported application)
endif
ifneq ($(filter $(value APP),$(SUPPORTED_APPS)),$(value APP))
$(error Unsupported APP selection; supported: $(SUPPORTED_APPS))
endif
RECOVERY ?= off
ifneq ($(filter $(value RECOVERY),on off),$(value RECOVERY))
$(error RECOVERY must be on or off)
endif
ifneq ($(words $(value RECOVERY)),1)
$(error RECOVERY must select exactly one value)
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
  ipc ipc-integration watchdog pcie-dma msi-software msi-physical \
  dma-owner dma-cache dma-edge dma-completion ep0-match ep0-late \
  ep0-recovery out-stop cancellation route-fault disable-fault noops \
  midi-out midi-wrap raw-out raw-in midi-in-stress midi-backpressure \
  exact-dma-in exact-dma-out foreground-profile console-fault \
  console-watchdog console-completion
ifneq ($(words $(value DIAG)),1)
$(error DIAG must select exactly one named procedure)
endif
ifneq ($(filter $(value DIAG),$(SUPPORTED_DIAGNOSTICS)),$(value DIAG))
$(error Unknown DIAG procedure)
endif
include userspace/applications/$(APP)/application.mk

.DEFAULT_GOAL := all
SRC_DIR := src
FIRMWARE ?= production
ifneq ($(words $(value FIRMWARE)),1)
$(error FIRMWARE must select production or development)
endif
ifneq ($(filter $(value FIRMWARE),production development),$(value FIRMWARE))
$(error Unsupported FIRMWARE selection)
endif
ifeq ($(FIRMWARE),development)
BUILD_DIR := obj/development/$(APP)
else
BUILD_DIR := obj/$(APP)
endif
ifeq ($(RECOVERY),on)
ifneq ($(FIRMWARE):$(DIAG),development:none)
$(error RECOVERY=on requires FIRMWARE=development DIAG=none)
endif
endif
RECOVERY_ENABLED := $(if $(filter on,$(RECOVERY)),1,0)
OBJ_DIR := $(BUILD_DIR)/kernel
DEVELOPMENT := $(if $(filter development,$(FIRMWARE)),1,0)
ifeq ($(FIRMWARE),production)
DIAG_IDENT := $(DIAG):$(DIAG_CONTEXT):$(DIAG_PORT):$(DIAG_CABLE)
DIAG_MEMORY := $(DIAG_PA):$(DIAG_DURATION)
ifneq ($(DIAG_IDENT):$(DIAG_MEMORY),none:0:0:0:0:30000)
$(error Diagnostic selection/parameters require FIRMWARE=development)
endif
endif


TARGET  := kernel8.img
ELF     := $(BUILD_DIR)/kernel8.elf
PROFILE_IMAGE := $(BUILD_DIR)/kernel8.img

C_SRCS := $(wildcard $(SRC_DIR)/*.c)
S_SRCS := $(wildcard $(SRC_DIR)/*.S)
ifeq ($(FIRMWARE),development)
C_SRCS += $(wildcard $(SRC_DIR)/development/*.c)
S_SRCS += $(wildcard $(SRC_DIR)/development/*.S)
endif

C_OBJS := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(C_SRCS))
S_OBJS := $(patsubst $(SRC_DIR)/%.S,$(OBJ_DIR)/%.S.o,$(S_SRCS))

C_OBJS += $(OBJ_DIR)/common/memory.o $(OBJ_DIR)/common/format.o
OBJS    := $(S_OBJS) $(C_OBJS)
DEPS    := $(OBJS:.o=.d)

ARCHFLAGS := -mcpu=cortex-a72

CFLAGS := \
  -std=gnu17 \
  -DORGOS_DEVELOPMENT=$(DEVELOPMENT) \
  -DORGOS_RECOVERY=$(RECOVERY_ENABLED) -Isrc \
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

KERNEL_SCRIPT := $(BUILD_DIR)/kernel.ld
LDFLAGS := -T $(KERNEL_SCRIPT)

.PHONY: all profile clean publish-force
.DELETE_ON_ERROR:

all: $(TARGET)

# Different applications may build this target concurrently. It never
# publishes to the shared top-level destination.
profile: $(PROFILE_IMAGE)

# Always compare bytes: an older cached selection must replace a newer
# different image. One writer per Make invocation; concurrent top-level
# publishers and concurrent same-application builds are unsupported.
$(TARGET): $(PROFILE_IMAGE) tools/publish_image.py publish-force
	$(PYTHON) tools/publish_image.py $(PROFILE_IMAGE) $@

$(PROFILE_IMAGE): $(ELF)
	$(OBJCOPY_COMMAND) $< $@

$(ELF): $(OBJS) $(OBJ_DIR)/application.embed.o $(KERNEL_SCRIPT) | user-checked
	$(KERNEL_LINK_COMMAND) -o $@

$(KERNEL_SCRIPT): link.ld src/kernel_image_layout.h src/memory_limits.h \
                  src/el0_layout.h | $(OBJ_DIR)
	$(KERNEL_CPP_COMMAND) $< -o $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(KERNEL_C_COMMAND) -c $< -o $@

$(OBJ_DIR)/%.S.o: $(SRC_DIR)/%.S | $(OBJ_DIR)
	$(KERNEL_AS_COMMAND) -c $< -o $@

$(OBJ_DIR):
	mkdir -p $@ $(OBJ_DIR)/development

# Independent application link, followed by checked kernel embedding.
USER_DIR := $(BUILD_DIR)/userspace
USER_CONFIG := $(USER_DIR)/application.build
USER_IDENTITY := $(USER_DIR)/application.identity.h
# Each memory object is compiled for its own execution environment.
MEMORY_CFLAGS := -fno-tree-loop-distribute-patterns

USER_INPUTS := $(USER_SOURCES) $(USER_SHARED_SOURCES) $(USER_RUNTIME_SOURCES)
USER_OBJS := $(addprefix $(USER_DIR)/,$(patsubst userspace/%,%,$(USER_INPUTS)))
USER_OBJS := $(USER_OBJS:.S=.S.o)
USER_OBJS := $(USER_OBJS:.c=.o)
USER_DEPS := $(USER_OBJS:.o=.d)
USER_SCRIPT := $(USER_DIR)/application.ld
USER_ELF := $(USER_DIR)/application.unchecked.elf
USER_PRODUCTS := $(addprefix $(USER_DIR)/application.,elf bin json)
USER_EMBED := $(USER_DIR)/application.embed.S \
  $(USER_DIR)/application.image.inc
USER_INVALID := $(USER_PRODUCTS) $(USER_EMBED) \
  $(OBJ_DIR)/application.embed.o $(OBJ_DIR)/application_image.o
USER_OPT ?= -O2
USER_CFLAGS := -std=gnu17 $(ARCHFLAGS) -ffreestanding -fno-builtin \
  -fno-stack-protector -fno-pic -fno-pie -mgeneral-regs-only \
  -mstrict-align -mcmodel=small -Wall -Wextra $(USER_OPT) -nostdinc \
  -fno-unwind-tables -fno-asynchronous-unwind-tables -fstack-usage -MD -MP
USER_ASFLAGS := $(ARCHFLAGS) -ffreestanding -fno-pic -fno-pie \
  -mgeneral-regs-only -mstrict-align -nostdinc -MD -MP
USER_CHECK := $(PYTHON) tools/user_image.py
USER_CHECK_ARGS = --elf $(USER_ELF) --layout $(USER_SCRIPT) \
  --output $(USER_DIR) --kernel-output $(OBJ_DIR) \
  --entry $(USER_ENTRY) \
  --objects $(USER_OBJS) --dependencies $(USER_DEPS)

.PHONY: userspace userspace-check user-checked
userspace: user-checked

# One publication recipe shared by standalone and kernel builds, including
# make -j all userspace. No recursive build can race this grouped target.
$(USER_PRODUCTS) &: $(USER_ELF) tools/user_image.py $(USER_CONFIG)
	$(USER_CHECK) package $(USER_CHECK_ARGS) --objcopy $(OBJCOPY)

user-checked: $(USER_PRODUCTS)
	$(USER_CHECK) check $(USER_CHECK_ARGS)

# Recheck published bytes/metadata without regenerating them.
userspace-check:
	$(USER_CHECK) check $(USER_CHECK_ARGS)

USER_HEADERS := $(addprefix $(USER_DIR)/include/,syscall_abi.h ipc_abi.h \
  console_abi.h time_abi.h usb_abi.h memory_abi.h system_abi.h observation_abi.h midi_abi.h)

$(USER_DIR)/%.o: userspace/%.c $(USER_HEADERS) | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(@D)
	$(USER_C_COMMAND) -c $< -o $@

$(USER_DIR)/%.S.o: userspace/%.S $(USER_HEADERS) | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(@D)
	$(USER_AS_COMMAND) -c $< -o $@

# One source, two independent objects; no kernel object enters the app link.
$(OBJ_DIR)/common/memory.o: common/memory.c | $(OBJ_DIR)
	mkdir -p $(@D)
	$(KERNEL_MEMORY_COMMAND) -c $< -o $@

$(OBJ_DIR)/common/format.o: common/format.c | $(OBJ_DIR)
	mkdir -p $(@D)
	$(KERNEL_C_COMMAND) -c $< -o $@

$(USER_DIR)/common/format.o: common/format.c | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(@D)
	$(USER_C_COMMAND) -c $< -o $@

$(USER_DIR)/common/memory.o: common/memory.c | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(@D)
	$(USER_MEMORY_COMMAND) -c $< -o $@

# Only explicitly approved syscall and service ABI constants cross here.
# Do not add -Isrc to application compilation.
$(USER_HEADERS): $(USER_DIR)/include/%.h: src/%.h | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(USER_DIR)/include
	cp $< $@

$(USER_SCRIPT): userspace/application.ld.S src/el0_layout.h \
    $(USER_CONFIG) | $(USER_DIR)
	rm -f $(USER_INVALID)
	$(USER_CPP_COMMAND) $< -o $@

# Explicit objects only: no startup files, library search or kernel exports.
$(USER_ELF): $(USER_OBJS) $(USER_SCRIPT)
	rm -f $(USER_INVALID)
	$(USER_LINK_COMMAND) -o $@

$(USER_DIR):
	mkdir -p $@

$(USER_EMBED) &: $(USER_PRODUCTS) tools/user_image.py | user-checked
	$(USER_CHECK) embed $(USER_CHECK_ARGS)

$(OBJ_DIR)/application.embed.o: $(USER_DIR)/application.embed.S \
    $(USER_PRODUCTS) | user-checked $(OBJ_DIR)
	$(KERNEL_AS_COMMAND) -c $< -o $@

$(OBJ_DIR)/application_image.o: src/application_image.c \
    $(USER_DIR)/application.image.inc | user-checked $(OBJ_DIR)
	$(KERNEL_IMAGE_C_COMMAND) -c $< -o $@

.PHONY: user-config-force
$(USER_CONFIG) $(USER_IDENTITY) &: user-config-force | $(USER_DIR)
	@printf '%s\n' '$(USER_NAME)' '$(USER_ENTRY)' \
	  '$(USER_INPUTS)' > $(USER_CONFIG).tmp
	@cmp -s $(USER_CONFIG).tmp $(USER_CONFIG) && \
	  rm $(USER_CONFIG).tmp || mv $(USER_CONFIG).tmp $(USER_CONFIG)
	@printf '%s\n' '// Trusted build identity; not executable metadata.' \
	  '#pragma once' '#define EMBEDDED_APPLICATION_NAME "$(USER_NAME)"' \
	  '#define EMBEDDED_APPLICATION_IS_CONSOLE $(if $(filter console,$(USER_NAME)),1,0)' \
	  > $(USER_IDENTITY).tmp
	@cmp -s $(USER_IDENTITY).tmp $(USER_IDENTITY) && \
	  rm $(USER_IDENTITY).tmp || mv $(USER_IDENTITY).tmp $(USER_IDENTITY)

$(OBJ_DIR)/main.o $(OBJ_DIR)/console_session.o: $(USER_IDENTITY)


$(OBJ_DIR)/console_session.o: src/console_session.c | $(OBJ_DIR)
	$(KERNEL_IMAGE_C_COMMAND) -c $< -o $@

$(OBJ_DIR)/main.o: src/main.c | $(OBJ_DIR)
	$(KERNEL_IMAGE_C_COMMAND) -c $< -o $@

# Commands are tracked by content, independently for each selection and
# execution environment. Changing flags/tools rebuilds actual consumers;
# an unchanged invocation preserves object and publication timestamps.
COMMAND_DIR := $(BUILD_DIR)/commands
STAMP := $(PYTHON) tools/build_stamp.py
KERNEL_C_COMMAND := $(CC) $(CFLAGS) -I$(USER_DIR)
KERNEL_MEMORY_COMMAND := $(CC) $(CFLAGS) $(MEMORY_CFLAGS) -fstack-usage
KERNEL_IMAGE_C_COMMAND := $(CC) $(CFLAGS) -I$(USER_DIR)
KERNEL_AS_COMMAND := $(CC) $(ASFLAGS)
USER_C_COMMAND := $(CC) $(USER_CFLAGS) -Iuserspace/include -I$(USER_DIR)/include
USER_MEMORY_COMMAND := $(CC) $(USER_CFLAGS) $(MEMORY_CFLAGS) -Iuserspace/include
USER_AS_COMMAND := $(CC) $(USER_ASFLAGS) \
  -Iuserspace/include -I$(USER_DIR)/include
KERNEL_LINK_COMMAND := $(LD) $(LDFLAGS) $(OBJS) $(OBJ_DIR)/application.embed.o
USER_LINK_COMMAND := $(LD) -T $(USER_SCRIPT) --orphan-handling=error \
  --build-id=none -z max-page-size=4096 $(USER_OBJS) \
  -Map=$(USER_DIR)/application.map

KERNEL_CPP_COMMAND := $(CC) -E -P -x c -DKERNEL_LINKER_SCRIPT -DORGOS_DEVELOPMENT=$(DEVELOPMENT) -Isrc
USER_CPP_COMMAND := $(CC) -E -P -x c -include src/el0_layout.h \
  -DAPPLICATION_ENTRY=$(USER_ENTRY)
OBJCOPY_COMMAND := $(OBJCOPY) -O binary

.PHONY: command-force
$(COMMAND_DIR)/kernel-c: command-force tools/build_stamp.py
	$(STAMP) $@ $(KERNEL_C_COMMAND)
$(COMMAND_DIR)/kernel-memory: command-force tools/build_stamp.py
	$(STAMP) $@ $(KERNEL_MEMORY_COMMAND)
$(COMMAND_DIR)/kernel-image-c: command-force tools/build_stamp.py
	$(STAMP) $@ $(KERNEL_IMAGE_C_COMMAND)
$(COMMAND_DIR)/kernel-as: command-force tools/build_stamp.py
	$(STAMP) $@ $(KERNEL_AS_COMMAND)
$(COMMAND_DIR)/user-c: command-force tools/build_stamp.py
	$(STAMP) $@ $(USER_C_COMMAND)
$(COMMAND_DIR)/user-memory: command-force tools/build_stamp.py
	$(STAMP) $@ $(USER_MEMORY_COMMAND)
$(COMMAND_DIR)/user-as: command-force tools/build_stamp.py
	$(STAMP) $@ $(USER_AS_COMMAND)
$(COMMAND_DIR)/kernel-link: command-force tools/build_stamp.py
	$(STAMP) $@ $(KERNEL_LINK_COMMAND)
$(COMMAND_DIR)/user-link: command-force tools/build_stamp.py
	$(STAMP) $@ $(USER_LINK_COMMAND)
$(COMMAND_DIR)/kernel-cpp: command-force tools/build_stamp.py
	$(STAMP) $@ $(KERNEL_CPP_COMMAND)
$(COMMAND_DIR)/user-cpp: command-force tools/build_stamp.py
	$(STAMP) $@ $(USER_CPP_COMMAND)
$(COMMAND_DIR)/objcopy: command-force tools/build_stamp.py
	$(STAMP) $@ $(OBJCOPY_COMMAND)

KERNEL_IMAGE_C_OBJS := $(OBJ_DIR)/main.o $(OBJ_DIR)/application_image.o \
  $(OBJ_DIR)/console_session.o
KERNEL_MEMORY_OBJ := $(OBJ_DIR)/common/memory.o
$(filter-out $(KERNEL_IMAGE_C_OBJS) $(KERNEL_MEMORY_OBJ),$(C_OBJS)): \
    $(COMMAND_DIR)/kernel-c
$(KERNEL_IMAGE_C_OBJS): $(COMMAND_DIR)/kernel-image-c
$(KERNEL_MEMORY_OBJ): $(COMMAND_DIR)/kernel-memory
$(S_OBJS) $(OBJ_DIR)/application.embed.o: $(COMMAND_DIR)/kernel-as
$(filter-out %.S.o $(USER_DIR)/common/memory.o,$(USER_OBJS)): $(COMMAND_DIR)/user-c
$(USER_DIR)/common/memory.o: $(COMMAND_DIR)/user-memory
$(filter %.S.o,$(USER_OBJS)): $(COMMAND_DIR)/user-as
$(ELF): $(COMMAND_DIR)/kernel-link
$(USER_ELF): $(COMMAND_DIR)/user-link
$(KERNEL_SCRIPT): $(COMMAND_DIR)/kernel-cpp
$(USER_SCRIPT): $(COMMAND_DIR)/user-cpp
$(PROFILE_IMAGE): $(COMMAND_DIR)/objcopy

clean:
	rm -rf obj $(TARGET)

-include $(DEPS) $(USER_DEPS)

ifeq ($(FIRMWARE),development)
DEVELOPMENT_HEADER := $(BUILD_DIR)/userspace/development_selection.h
.PHONY: development-config-force
$(DEVELOPMENT_HEADER): development-config-force tools/development_config.py | $(OBJ_DIR)
	$(PYTHON) tools/development_config.py --output $@ --app $(APP) \
	  --procedure $(DIAG) --context '$(DIAG_CONTEXT)' --port '$(DIAG_PORT)' \
	  --cable '$(DIAG_CABLE)' --pa '$(DIAG_PA)' --duration '$(DIAG_DURATION)'
$(C_OBJS): $(DEVELOPMENT_HEADER)
endif
