# Trusted ordinary C application and bounded startup diagnostic contract.
override USER_NAME := runtime_test
override USER_SOURCES := userspace/applications/runtime_test/main.c
override USER_ENTRY := _start
override USER_DIAGNOSTICS := runtime_test
override USER_SHARED_SOURCES := userspace/image_layout.S
override USER_RUNTIME_SOURCES := common/memory.c userspace/runtime/start.S \
  userspace/runtime/syscall.S userspace/runtime/syscall.c \
  userspace/runtime/ipc.c userspace/runtime/console.c
