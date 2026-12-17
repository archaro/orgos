// Application-private argument helpers. No kernel parsing or service calls.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Inputs are valid NUL-terminated strings; destinations/cursors are non-NULL.
// Failed matches/parses leave both cursor and destination unchanged. Token
// parsers accept one complete whitespace-delimited token; callers must also
// check console_arg_end() before issuing any service request with effects.
static inline bool console_arg_space(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
      c == '\v' || c == '\f';
}

static inline const char *console_arg_skip(const char *text) {
  while (console_arg_space(*text))
    text++;
  return text;
}

static inline bool console_arg_end(const char *text) {
  return *console_arg_skip(text) == '\0';
}

static inline bool console_arg_word(const char **input, const char *word) {
  const char *next = console_arg_skip(*input);
  while (*word && *next == *word) {
    next++;
    word++;
  }
  if (*word || (*next && !console_arg_space(*next)))
    return false;
  *input = console_arg_skip(next);
  return true;
}

static inline bool console_arg_command(const char **input, const char *word) {
  const char *next = *input;
  if (!console_arg_word(&next, word) || !console_arg_end(next))
    return false;
  *input = next;
  return true;
}

static inline unsigned int console_arg_digit(char c) {
  if (c >= '0' && c <= '9')
    return (unsigned int)(c - '0');
  if (c >= 'a' && c <= 'f')
    return (unsigned int)(c - 'a') + 10U;
  if (c >= 'A' && c <= 'F')
    return (unsigned int)(c - 'A') + 10U;
  return 16U;
}

static inline bool console_arg_number(const char **input, uint64_t *value,
    unsigned int base, uint64_t maximum) {
  const char *next = console_arg_skip(*input);
  if (base == 16U && next[0] == '0' &&
      (next[1] == 'x' || next[1] == 'X'))
    next += 2;
  uint64_t result = 0;
  bool found = false;
  unsigned int digit;
  while ((digit = console_arg_digit(*next)) < base) {
    if (digit > maximum || result > (maximum - digit) / base)
      return false;
    result = result * base + digit;
    found = true;
    next++;
  }
  if (!found || (*next && !console_arg_space(*next)))
    return false;
  *value = result;
  *input = console_arg_skip(next);
  return true;
}

static inline bool console_arg_u64(const char **input, uint64_t *value) {
  return console_arg_number(input, value, 10U, UINT64_MAX);
}

static inline bool console_arg_u32(const char **input, uint32_t *value) {
  uint64_t parsed;
  if (!console_arg_number(input, &parsed, 10U, UINT32_MAX))
    return false;
  *value = (uint32_t)parsed;
  return true;
}

static inline bool console_arg_hex64(const char **input, uint64_t *value) {
  return console_arg_number(input, value, 16U, UINT64_MAX);
}

// MIDI byte syntax is exactly two hex digits, with no 0x prefix.
static inline bool console_arg_hex_byte(const char **input, uint8_t *value) {
  const char *next = console_arg_skip(*input);
  unsigned int high = console_arg_digit(next[0]);
  if (high >= 16U)
    return false;
  unsigned int low = console_arg_digit(next[1]);
  if (low >= 16U || (next[2] && !console_arg_space(next[2])))
    return false;
  *value = (uint8_t)(high * 16U + low);
  *input = console_arg_skip(next + 2);
  return true;
}
