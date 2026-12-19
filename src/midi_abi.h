#pragma once
#define IPC_ENDPOINT_MIDI 7

#include "observation_abi.h"
#define IPC_MIDI_RECEIVER 0
#define IPC_MIDI_RECEIVER_SIZE 104
#define IPC_MIDI_INPUT 1
#define IPC_MIDI_INPUT_SIZE 160
#define IPC_MIDI_INPUT_CABLE 2
#define IPC_MIDI_INPUT_CABLE_SIZE 80
#define IPC_MIDI_OUTPUT 3
#define IPC_MIDI_OUTPUT_SIZE 176
#define IPC_MIDI_OUTPUT_LOSSES 4
#define IPC_MIDI_OUTPUT_LOSSES_SIZE 88

// Public aggregate policy information; device identity remains restricted.
#define IPC_MIDI_AUTO_STATUS 5
#define IPC_MIDI_AUTO_STATUS_SIZE 120
#define IPC_MIDI_SET_AUTO_ENABLED 6
#define IPC_MIDI_SET_AUTO_ENABLED_SIZE 24
#define IPC_MIDI_AUTO_DETAIL 7
#define IPC_MIDI_AUTO_DETAIL_SIZE 16
// SET request: u32 canonical enabled, u32 reserved zero (8 bytes).
