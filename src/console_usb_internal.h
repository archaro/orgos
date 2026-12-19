#pragma once

#include <stdbool.h>
#include <stdint.h>

// Internal USB console command handlers.
// Not part of the USB subsystem API.

void cmd_usb_test_ep0match(void);
void cmd_usb_test_noops(void);
void cmd_usb_hubports(void);
void cmd_usb_enumerate(const char *args);
void cmd_usb_recover(const char *args);
void cmd_usb_lifecycle_port(const char *args);
void cmd_usb_auto_ports(void);
void cmd_usb_auto(const char *args);
void cmd_usb_test_midiout(const char *args);
void cmd_usb_test_midiasync(const char *args);
void cmd_usb_test_midiin(const char *args);
void cmd_usb_test_midiwrap(const char *args);

const char *console_usb_speed_name(uint8_t speed);
