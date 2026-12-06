# Trusted build inputs for the existing acceptance workload.
override USER_NAME := acceptance
override USER_SOURCES := userspace/applications/acceptance/entry.S \
  userspace/applications/acceptance/acceptance.c
override USER_ENTRY := acceptance_entry
override USER_DIAGNOSTICS := acceptance
override USER_SHARED_SOURCES := userspace/image_layout.S
override USER_RUNTIME_SOURCES := common/memory.c \
  userspace/runtime/syscall.S userspace/runtime/syscall.c \
  userspace/runtime/ipc.c userspace/runtime/console.c
