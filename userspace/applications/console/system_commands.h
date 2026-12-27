#pragma once
#include "commands.h"
console_command_result_t console_system_fdt(const char *args,
    console_command_output_t output);
console_command_result_t console_system_cache(const char *args,
    console_command_output_t output);
console_command_result_t console_system_irq(const char *args,
    console_command_output_t output);
console_command_result_t console_system_process(const char *args,
    console_command_output_t output);
console_command_result_t console_system_terminal(const char *args,
    console_command_output_t output);
console_command_result_t console_system_kmap(const char *args,
    console_command_output_t output);
console_command_result_t console_system_pci(const char *args,
    console_command_output_t output);

console_command_result_t console_system_supervisor(const char *args,
    console_command_output_t output);

console_command_result_t console_system_application(const char *args,
    console_command_output_t output);
