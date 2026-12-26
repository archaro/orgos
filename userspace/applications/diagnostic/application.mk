# Independently linked ordinary C diagnostic application.
override USER_NAME := diagnostic
override USER_SOURCES := userspace/applications/diagnostic/main.c
override USER_ENTRY := _start
override USER_SHARED_SOURCES := userspace/image_layout.S
override USER_RUNTIME_SOURCES := common/memory.c common/format.c \
  userspace/runtime/start.S \
  userspace/runtime/syscall.S userspace/runtime/syscall.c \
  userspace/runtime/ipc.c userspace/runtime/console.c \
  userspace/runtime/time.c userspace/runtime/usb.c userspace/runtime/memory.c \
  userspace/runtime/system.c \
  userspace/runtime/observation.c userspace/runtime/usb_observation.c \
  userspace/runtime/midi_observation.c userspace/runtime/midi_ports.c userspace/runtime/midi_io.c
override USER_OPT := -O2
override USER_SECTION_FLAGS :=
override USER_LINK_FLAGS :=
