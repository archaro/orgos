# OrgOS - Raspberry Pi 4B, AArch64

CROSS   ?= aarch64-linux-gnu-
CC      := $(CROSS)gcc
LD      := $(CROSS)ld
OBJCOPY := $(CROSS)objcopy
PYTHON  ?= python3

SRC_DIR := src
OBJ_DIR := obj

TARGET  := kernel8.img
ELF     := $(OBJ_DIR)/kernel8.elf

C_SRCS := $(wildcard $(SRC_DIR)/*.c)
S_SRCS := $(wildcard $(SRC_DIR)/*.S)

C_OBJS := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(C_SRCS))
S_OBJS := $(patsubst $(SRC_DIR)/%.S,$(OBJ_DIR)/%.S.o,$(S_SRCS))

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

KERNEL_SCRIPT := $(OBJ_DIR)/kernel.ld
LDFLAGS := -T $(KERNEL_SCRIPT)

.PHONY: all clean
.DELETE_ON_ERROR:

all: $(TARGET)

$(TARGET): $(ELF)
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
USER_DIR := $(OBJ_DIR)/userspace
USER_OBJS := $(USER_DIR)/entry.S.o $(USER_DIR)/acceptance.o
USER_DEPS := $(USER_OBJS:.o=.d)
USER_SCRIPT := $(USER_DIR)/application.ld
USER_ELF := $(USER_DIR)/application.unchecked.elf
USER_PRODUCTS := $(addprefix $(USER_DIR)/application.,elf bin json)
USER_EMBED := $(USER_DIR)/application.embed.S $(USER_DIR)/application.image.inc \
  $(USER_DIR)/application.acceptance.h
USER_INVALID := $(USER_PRODUCTS) $(USER_EMBED) \
  $(OBJ_DIR)/application.embed.o $(OBJ_DIR)/application_image.o
USER_CFLAGS := -std=gnu17 $(ARCHFLAGS) -ffreestanding -fno-builtin \
  -fno-stack-protector -fno-pic -fno-pie -mgeneral-regs-only \
  -mstrict-align -mcmodel=small -Wall -Wextra -O2 -nostdinc \
  -fno-unwind-tables -fno-asynchronous-unwind-tables -fstack-usage -MMD -MP
USER_ASFLAGS := $(ARCHFLAGS) -ffreestanding -fno-pic -fno-pie \
  -mgeneral-regs-only -mstrict-align -nostdinc -MMD -MP
USER_CHECK := $(PYTHON) tools/user_image.py
USER_CHECK_ARGS = --elf $(USER_ELF) --layout $(USER_SCRIPT) \
  --output $(USER_DIR) --objects $(USER_OBJS) --dependencies $(USER_DEPS)

.PHONY: userspace userspace-check user-checked
userspace: user-checked

# One publication recipe shared by standalone and kernel builds, including
# make -j all userspace. No recursive build can race this grouped target.
$(USER_PRODUCTS) &: $(USER_ELF) tools/user_image.py
	$(USER_CHECK) package $(USER_CHECK_ARGS) --objcopy $(OBJCOPY)

user-checked: $(USER_PRODUCTS)
	$(USER_CHECK) check $(USER_CHECK_ARGS)

# Recheck published bytes/metadata without regenerating them.
userspace-check:
	$(USER_CHECK) check $(USER_CHECK_ARGS)

$(USER_DIR)/acceptance.o: userspace/acceptance.c \
    $(USER_DIR)/include/ipc_abi.h $(USER_DIR)/include/syscall_abi.h | $(USER_DIR)
	rm -f $(USER_INVALID)
	$(CC) $(USER_CFLAGS) -I$(USER_DIR)/include -c $< -o $@

$(USER_DIR)/entry.S.o: userspace/entry.S $(USER_DIR)/include/syscall_abi.h
	rm -f $(USER_INVALID)
	$(CC) $(USER_ASFLAGS) -I$(USER_DIR)/include -c $< -o $@

# Explicit prerequisites above select only syscall_abi.h and ipc_abi.h.
# Do not add -Isrc to application compilation.
USER_HEADERS := $(USER_DIR)/include/syscall_abi.h $(USER_DIR)/include/ipc_abi.h
$(USER_HEADERS): $(USER_DIR)/include/%.h: src/%.h | $(USER_DIR)
	rm -f $(USER_INVALID)
	mkdir -p $(USER_DIR)/include
	cp $< $@

$(USER_SCRIPT): userspace/application.ld.S src/el0_layout.h | $(USER_DIR)
	rm -f $(USER_INVALID)
	$(CC) -E -P -x c -include src/el0_layout.h $< -o $@

# Explicit objects only: no startup files, library search or kernel exports.
$(USER_ELF): $(USER_OBJS) $(USER_SCRIPT)
	rm -f $(USER_INVALID)
	$(LD) -T $(USER_SCRIPT) --orphan-handling=error --build-id=none \
	  -z max-page-size=4096 $(USER_OBJS) -Map=$(USER_DIR)/application.map -o $@

$(USER_DIR): | $(OBJ_DIR)
	mkdir -p $@

$(USER_EMBED) &: $(USER_PRODUCTS) tools/user_image.py | user-checked
	$(USER_CHECK) embed $(USER_CHECK_ARGS)

$(OBJ_DIR)/application.embed.o: $(USER_DIR)/application.embed.S \
    $(USER_PRODUCTS) | user-checked
	$(CC) $(ASFLAGS) -c $< -o $@

$(OBJ_DIR)/application_image.o: src/application_image.c \
    $(USER_DIR)/application.image.inc | user-checked
	$(CC) $(CFLAGS) -I$(USER_DIR) -c $< -o $@

$(OBJ_DIR)/application_admission_diag.o: src/application_admission_diag.c \
    $(USER_DIR)/application.acceptance.h | user-checked
	$(CC) $(CFLAGS) -I$(USER_DIR) -c $< -o $@

clean:
	rm -rf $(OBJ_DIR) $(TARGET)

-include $(DEPS) $(USER_DEPS)
