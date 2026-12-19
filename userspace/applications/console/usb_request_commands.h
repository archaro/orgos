#pragma once
#include "commands.h"
// Application-private dispatch; only recognized hardware/request syntax acts.
console_command_result_t console_usb_hardware(const char *args,
    console_command_output_t output, bool *handled);
