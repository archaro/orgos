# Independently linked ordinary C console application.
override USER_NAME := console
# Keep only routines reachable from this statically linked application.
override USER_OPT := -Os
override USER_SECTION_FLAGS := -ffunction-sections -fdata-sections
override USER_LINK_FLAGS := --gc-sections
override USER_SOURCES := userspace/applications/console/main.c \
  userspace/applications/console/editor.c \
  userspace/applications/console/commands.c \
  userspace/applications/console/memory_commands.c \
  userspace/applications/console/system_commands.c \
  userspace/applications/console/usb_midi_commands.c \
  userspace/applications/console/usb_request_commands.c \
  userspace/applications/console/midi_commands.c \
  userspace/applications/console/midi_common.c \
  userspace/applications/console/midi_port_commands.c \
  userspace/applications/console/midi_io_commands.c \
  userspace/applications/console/midi_work.c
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
