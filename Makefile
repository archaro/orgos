# OrgOS - Raspberry Pi 4B, AArch64

CROSS   ?= aarch64-linux-gnu-
CC      := $(CROSS)gcc
LD      := $(CROSS)ld
OBJCOPY := $(CROSS)objcopy
PYTHON  ?= python3

# Check the exact allowlist before expanding APP into any path or recipe.
APP ?= acceptance
SUPPORTED_APPS := acceptance runtime_test
ifneq ($(words $(value APP)),1)
$(error APP must select exactly one supported application)
endif
ifneq ($(filter $(value APP),$(SUPPORTED_APPS)),$(value APP))
$(error Unsupported APP selection; supported: $(SUPPORTED_APPS))
endif
include userspace/applications/$(APP)/application.mk

.DEFAULT_GOAL := all
SRC_DIR := src
BUILD_DIR := obj/$(APP)
OBJ_DIR := $(BUILD_DIR)/kernel

TARGET  := kernel8.img
ELF     := $(BUILD_DIR)/kernel8.elf
PROFILE_IMAGE := $(BUILD_DIR)/kernel8.img

C_SRCS := $(wildcard $(SRC_DIR)/*.c)
S_SRCS := $(wildcard $(SRC_DIR)/*.S)

C_OBJS := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(C_SRCS))
S_OBJS := $(patsubst $(SRC_DIR)/%.S,$(OBJ_DIR)/%.S.o,$(S_SRCS))

C_OBJS += $(OBJ_DIR)/common/memory.o
OBJS    := $(S_OBJS) $(C_OBJS)
DEPS    := $(OBJS:.o=.d)

ARCHFLAGS := -mcpu=cortex-a72

CFLAGS := \
  -std=gnu17 \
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
  -MMD -MP

ASFLAGS := \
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
	$(OBJCOPY) -O binary $< $@

$(ELF): $(OBJS) $(OBJ_DIR)/application.embed.o $(KERNEL_SCRIPT) | user-checked
	$(LD) $(LDFLAGS) $(OBJS) $(OBJ_DIR)/application.embed.o -o $@

$(KERNEL_SCRIPT): link.ld src/kernel_image_layout.h | $(OBJ_DIR)
	$(CC) -E -P -x c -DKERNEL_LINKER_SCRIPT -Isrc $< -o $@

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/%.S.o: $(SRC_DIR)/%.S | $(OBJ_DIR)
	$(CC) $(ASFLAGS) -c $< -o $@

$(OBJ_DIR):
	mkdir -p $@

# Independent application link, followed by checked kernel embedding.
USER_DIR := $(BUILD_DIR)/userspace
USER_CONFIG := $(USER_DIR)/application.build
USER_IDENTITY := $(USER_DIR)/application.identity.h
USER_DIAG_VALUE := $(if $(filter acceptance,$(USER_DIAGNOSTICS)),1,0)
USER_STARTUP_VALUE := $(if $(filter runtime_test,$(USER_DIAGNOSTICS)),1,0)
USER_DIAG_FLAG := -DAPPLICATION_ACCEPTANCE_DIAGNOSTICS=$(USER_DIAG_VALUE) \
  -DAPPLICATION_STARTUP_DIAGNOSTICS=$(USER_STARTUP_VALUE)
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
ifeq ($(USER_DIAGNOSTICS),acceptance)
USER_PRODUCTS += $(USER_DIR)/application.acceptance.json
USER_ACCEPTANCE_HEADER := $(USER_DIR)/application.acceptance.h
endif
USER_EMBED := $(USER_DIR)/application.embed.S \
  $(USER_DIR)/application.image.inc \
  $(USER_ACCEPTANCE_HEADER)
USER_INVALID := $(USER_PRODUCTS) $(USER_EMBED) \
  $(USER_DIR)/application.acceptance.json \
  $(USER_DIR)/application.acceptance.h \
  $(OBJ_DIR)/application.embed.o $(OBJ_DIR)/application_image.o
USER_CFLAGS := -std=gnu17 $(ARCHFLAGS) -ffreestanding -fno-builtin \
  -fno-stack-protector -fno-pic -fno-pie -mgeneral-regs-only \
  -mstrict-align -mcmodel=small -Wall -Wextra -O2 -nostdinc \
  -fno-unwind-tables -fno-asynchronous-unwind-tables -fstack-usage -MD -MP
USER_ASFLAGS := $(ARCHFLAGS) -ffreestanding -fno-pic -fno-pie \
  -mgeneral-regs-only -mstrict-align -nostdinc -MD -MP
USER_CHECK := $(PYTHON) tools/user_image.py
USER_CHECK_ARGS = --elf $(USER_ELF) --layout $(USER_SCRIPT) \
  --output $(USER_DIR) --kernel-output $(OBJ_DIR) \
  --entry $(USER_ENTRY) \
  --diagnostics $(USER_DIAGNOSTICS) \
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

USER_HEADERS := $(USER_DIR)/include/syscall_abi.h $(USER_DIR)/include/ipc_abi.h

$(USER_DIR)/%.o: userspace/%.c $(USER_HEADERS) | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -Iuserspace/include -I$(USER_DIR)/include -c $< -o $@

$(USER_DIR)/%.S.o: userspace/%.S $(USER_HEADERS) | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(@D)
	$(CC) $(USER_ASFLAGS) -Iuserspace/include -I$(USER_DIR)/include -c $< -o $@

# One source, two independent objects; no kernel object enters the app link.
$(OBJ_DIR)/common/memory.o: common/memory.c | $(OBJ_DIR)
	mkdir -p $(@D)
	$(CC) $(CFLAGS) $(MEMORY_CFLAGS) -fstack-usage -c $< -o $@

$(USER_DIR)/common/memory.o: common/memory.c | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) $(MEMORY_CFLAGS) -Iuserspace/include -c $< -o $@

# Only syscall_abi.h and ipc_abi.h cross the staged header boundary.
# Do not add -Isrc to application compilation.
$(USER_HEADERS): $(USER_DIR)/include/%.h: src/%.h | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(USER_DIR)/include
	cp $< $@

$(USER_SCRIPT): userspace/application.ld.S src/el0_layout.h \
    $(USER_CONFIG) | $(USER_DIR)
	rm -f $(USER_INVALID)
	$(CC) -E -P -x c -include src/el0_layout.h \
	  -DAPPLICATION_ENTRY=$(USER_ENTRY) $< -o $@

# Explicit objects only: no startup files, library search or kernel exports.
$(USER_ELF): $(USER_OBJS) $(USER_SCRIPT)
	rm -f $(USER_INVALID)
	$(LD) -T $(USER_SCRIPT) --orphan-handling=error --build-id=none \
	  -z max-page-size=4096 $(USER_OBJS) -Map=$(USER_DIR)/application.map -o $@

$(USER_DIR):
	mkdir -p $@

$(USER_EMBED) &: $(USER_PRODUCTS) tools/user_image.py | user-checked
	$(USER_CHECK) embed $(USER_CHECK_ARGS)

$(OBJ_DIR)/application.embed.o: $(USER_DIR)/application.embed.S \
    $(USER_PRODUCTS) | user-checked $(OBJ_DIR)
	$(CC) $(ASFLAGS) -c $< -o $@

$(OBJ_DIR)/application_image.o: src/application_image.c \
    $(USER_DIR)/application.image.inc | user-checked $(OBJ_DIR)
	$(CC) $(CFLAGS) -I$(USER_DIR) -c $< -o $@

$(OBJ_DIR)/application_admission_diag.o: src/application_admission_diag.c \
    $(USER_ACCEPTANCE_HEADER) $(USER_CONFIG) | user-checked $(OBJ_DIR)
	$(CC) $(CFLAGS) $(USER_DIAG_FLAG) -fstack-usage -I$(USER_DIR) -c $< -o $@

$(OBJ_DIR)/console_user_memory.o $(OBJ_DIR)/console_ipc.o: $(USER_CONFIG)
$(OBJ_DIR)/console_user_memory.o $(OBJ_DIR)/console_ipc.o: \
  CFLAGS += $(USER_DIAG_FLAG)

.PHONY: user-config-force
$(USER_CONFIG) $(USER_IDENTITY) &: user-config-force | $(USER_DIR)
	@printf '%s\n' '$(USER_NAME)' '$(USER_ENTRY)' '$(USER_DIAGNOSTICS)' \
	  '$(USER_INPUTS)' > $(USER_CONFIG).tmp
	@cmp -s $(USER_CONFIG).tmp $(USER_CONFIG) && \
	  rm $(USER_CONFIG).tmp || mv $(USER_CONFIG).tmp $(USER_CONFIG)
	@printf '%s\n' '// Trusted build identity; not executable metadata.' \
	  '#pragma once' '#define EMBEDDED_APPLICATION_NAME "$(USER_NAME)"' \
	  > $(USER_IDENTITY).tmp
	@cmp -s $(USER_IDENTITY).tmp $(USER_IDENTITY) && \
	  rm $(USER_IDENTITY).tmp || mv $(USER_IDENTITY).tmp $(USER_IDENTITY)

$(OBJ_DIR)/main.o: src/main.c $(USER_IDENTITY) | $(OBJ_DIR)
	$(CC) $(CFLAGS) -I$(USER_DIR) -c $< -o $@

clean:
	rm -rf obj $(TARGET)

-include $(DEPS) $(USER_DEPS)
