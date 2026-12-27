// Focused host checks of shared formatting, parsing and EL0 dispatch.
// Service stubs observe requests only; no hardware/IPC acceptance is claimed.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <orgos/format.h>
#include <orgos/syscall.h>
#include <orgos/time.h>
#include <orgos/usb.h>
#include <orgos/ipc.h>

orgos_ipc_result_t orgos_ipc_call(uint64_t endpoint, uint64_t operation,
    const void *request, size_t length, void *reply, size_t capacity) {
  (void)endpoint; (void)operation; (void)request; (void)length;
  (void)reply; (void)capacity;
  return (orgos_ipc_result_t){SYSCALL_ENOSYS, 0};
}
#include "../userspace/applications/console/args.h"
#include "../userspace/applications/console/commands.h"

static char bytes[4096];
static size_t used, limit;
static bool failed;
static unsigned int queries, mutations;
static orgos_status_t service_status;
static uint64_t context_id, microseconds;
static orgos_usb_auto_info_t usb_info;

static void reset_output(size_t capacity) {
  memset(bytes, 0, sizeof(bytes));
  used = 0;
  limit = capacity;
  failed = false;
}

static bool emit(char c, void *context) {
  assert(context == bytes && !failed);
  if (used == limit) {
    failed = true;
    return false;
  }
  assert(used + 1 < sizeof(bytes));
  bytes[used++] = c;
  return true;
}

static void trusted_emit(char c, void *context) {
  assert(emit(c, context));
}

static bool render(const char *fmt, ...) {
  va_list args;
  va_start(args, fmt);
  bool ok = format_vprintf_checked(emit, bytes, fmt, args);
  va_end(args);
  return ok;
}

static void expect_format(const char *expected, const char *fmt, ...) {
  va_list args, copy;
  va_start(args, fmt);
  va_copy(copy, args);
  reset_output(sizeof(bytes) - 1);
  assert(!format_vprintf_checked(NULL, bytes, fmt, copy));
  assert(used == 0);
  assert(format_vprintf_checked(emit, bytes, fmt, copy));
  va_end(copy);
  assert(strcmp(bytes, expected) == 0);
  reset_output(sizeof(bytes) - 1);
  format_vprintf(trusted_emit, bytes, fmt, args);
  va_end(args);
  assert(strcmp(bytes, expected) == 0);
}

static void formatting(void) {
  expect_format("-2147483648 -9223372036854775808 18446744073709551615",
      "%d %lld %llu", INT32_MIN, (long long)INT64_MIN,
      (unsigned long long)UINT64_MAX);
  expect_format("-9223372036854775808 18446744073709551615 "
      "-9223372036854775808 18446744073709551615",
      "%ld %lu %zd %zu", (long)INT64_MIN, (unsigned long)UINT64_MAX,
      (ptrdiff_t)INT64_MIN, (size_t)UINT64_MAX);
  expect_format("0000abcd FFFFFFFFFFFFFFFF -0012   -12 0 A % (null)",
      "%08x %llX %05d %5i %u %c %% %s", 0xabcdU,
      (unsigned long long)UINT64_MAX, -12, -12, 0U, 'A', (const char *)NULL);
  expect_format("0x0000000000001234", "%p", (void *)(uintptr_t)0x1234);
  expect_format("%? %", "%q %");
  expect_format("", "%ll"); // Preserve incomplete-modifier behavior.
  reset_output(sizeof(bytes) - 1);
  assert(render("%9999999999999999999999999999u", 7U));
  assert(used == 256 && bytes[255] == '7');
  for (size_t i = 0; i < 255; i++)
    assert(bytes[i] == ' ');

  // Fail at every position, including sign, padding, prefix and digits.
  static const char expected[] = "ab:-0012:0x0000000000001234:END:%?";
  for (size_t n = 0; n < sizeof(expected) - 1; n++) {
    reset_output(n);
    assert(!render("%s:%05d:%p:%s:%q", "ab", -12,
        (void *)(uintptr_t)0x1234, "END"));
    assert(failed && used == n && memcmp(bytes, expected, n) == 0);
  }
  reset_output(0);
  assert(render(""));
  assert(!failed && !render(NULL));
}

static void parsing(void) {
  const char *input = " \tstatus \r\n";
  assert(console_arg_command(&input, "status") && console_arg_end(input));
  input = "status extra";
  const char *before = input;
  assert(!console_arg_command(&input, "status") && input == before);
  assert(console_arg_word(&input, "status") && strcmp(input, "extra") == 0);
  input = "statusx";
  before = input;
  assert(!console_arg_word(&input, "status") && input == before);

  uint64_t value = 0;
  input = "18446744073709551615 next";
  assert(console_arg_u64(&input, &value) && value == UINT64_MAX);
  assert(strcmp(input, "next") == 0);
  input = "0";
  assert(console_arg_u64(&input, &value) && value == 0);
  const char *invalid[] = {"", " ", "-1", "+1", "1x", "1.0",
      "18446744073709551616", "99999999999999999999999999999999"};
  for (size_t n = 0; n < sizeof(invalid) / sizeof(invalid[0]); n++) {
    input = before = invalid[n];
    value = 99;
    assert(!console_arg_u64(&input, &value));
    assert(input == before && value == 99);
  }
  uint32_t narrow = 0;
  input = "4294967295";
  assert(console_arg_u32(&input, &narrow) && narrow == UINT32_MAX);
  input = before = "4294967296";
  assert(!console_arg_u32(&input, &narrow));
  assert(input == before && narrow == UINT32_MAX);
  input = "0xFFFFFFFFffffffff";
  assert(console_arg_hex64(&input, &value) && value == UINT64_MAX);
  input = "aBcd";
  assert(console_arg_hex64(&input, &value) && value == 0xabcd);
  const char *bad_hex[] = {"0x", "0x1g", "10000000000000000", "-ff"};
  for (size_t n = 0; n < sizeof(bad_hex) / sizeof(bad_hex[0]); n++) {
    input = before = bad_hex[n];
    value = 99;
    assert(!console_arg_hex64(&input, &value));
    assert(input == before && value == 99);
  }
  uint8_t byte = 0;
  input = " ff 00";
  assert(console_arg_hex_byte(&input, &byte) && byte == 255);
  assert(console_arg_hex_byte(&input, &byte) && byte == 0);
  const char *bad_byte[] = {"", "f", "fff", "0xff", "fg", "00x"};
  for (size_t n = 0; n < sizeof(bad_byte) / sizeof(bad_byte[0]); n++) {
    input = before = bad_byte[n];
    byte = 99;
    assert(!console_arg_hex_byte(&input, &byte));
    assert(input == before && byte == 99);
  }
}

orgos_context_result_t orgos_get_context_id(void) {
  queries++;
  return (orgos_context_result_t){service_status, context_id};
}

orgos_uptime_result_t orgos_get_uptime(void) {
  queries++;
  return (orgos_uptime_result_t){service_status, microseconds};
}

orgos_usb_auto_result_t orgos_usb_get_auto_status(void) {
  queries++;
  return (orgos_usb_auto_result_t){service_status, usb_info};
}

orgos_status_t orgos_usb_set_auto_enabled(bool enabled) {
  mutations++;
  if (service_status == SYSCALL_OK)
    usb_info.enabled = enabled;
  return service_status;
}

static bool present(const char *text, size_t length) {
  for (size_t i = 0; i < length; i++)
    if (!emit(text[i], bytes))
      return false;
  return true;
}

static console_command_result_t dispatch(const char *text) {
  char line[256];
  assert(strlen(text) < sizeof(line));
  strcpy(line, text);
  return console_command_dispatch(line, present);
}

static void expect_command(const char *command, const char *expected) {
  reset_output(sizeof(bytes) - 1);
  assert(dispatch(command) == COMMAND_CONTINUE);
  assert(strcmp(bytes, expected) == 0);
}

static void commands(void) {
  context_id = UINT64_MAX;
  expect_command("context", "Execution context: 18446744073709551615\r\n");
  microseconds = 90061000000ULL;
  expect_command("uptime", "OrgOS uptime: 1 day, 1h 1m 1s\r\n");
  microseconds = 172800000000ULL;
  expect_command("uptime", "OrgOS uptime: 2 days, 0h 0m 0s\r\n");
  expect_command(" echo  %llu ", "%llu \r\n");
  const char *bad[] = {"usb auto on extra",
      "usb auto off status", "usb auto onward", "usb auto status extra"};
  expect_command("application list", "  service/transport failure\r\n");
  expect_command("process list", "  service/transport failure\r\n");
  expect_command("el0ctx status", "No such command.\r\n");
  expect_command("process launch console", "Usage: process list | status <slot>\r\n");
  expect_command("usb", "  service/transport failure\r\n");
  unsigned int before_queries = queries, before_mutations = mutations;
  for (size_t n = 0; n < sizeof(bad) / sizeof(bad[0]); n++)
    expect_command(bad[n], "Usage: usb auto [status|on|off]\r\n");
  assert(queries == before_queries && mutations == before_mutations);
  expect_command(" usb auto on \t", "USB auto enumeration: ON\r\n");
  assert(usb_info.enabled && mutations == before_mutations + 1);
  service_status = SYSCALL_EACCES;
  expect_command("usb auto off", "USB policy permission denied.\r\n");
  assert(usb_info.enabled);
  service_status = SYSCALL_OK;
  usb_info.attempts = UINT32_MAX;
  const char *formatted[] = {"context", "uptime", "help", "usb auto"};
  for (size_t n = 0; n < sizeof(formatted) / sizeof(formatted[0]); n++) {
    reset_output(sizeof(bytes) - 1);
    assert(dispatch(formatted[n]) == COMMAND_CONTINUE);
    size_t length = used;
    for (size_t stop = 0; stop < length; stop++) {
      reset_output(stop);
      assert(dispatch(formatted[n]) == COMMAND_OUTPUT_ERROR);
      assert(failed && used == stop);
    }
  }
}

int main(void) {
  formatting();
  parsing();
  commands();
  reset_output(sizeof(bytes));assert(dispatch("restart")==COMMAND_RESTART);
  reset_output(sizeof(bytes));assert(dispatch("restart x")==COMMAND_CONTINUE);
  reset_output(sizeof(bytes));assert(dispatch("exit")==COMMAND_EXIT);
  puts("Console formatting, arguments and dispatch: PASS");
  return 0;
}
