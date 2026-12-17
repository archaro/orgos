#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "format.h"

static bool put_string(format_checked_putc_fn output, void *context,
    const char *s) {
  if (!s)
    s = "(null)";

  while (*s)
    if (!output(*s++, context))
      return false;
  return true;
}

static bool put_number(format_checked_putc_fn output, void *context,
    uint64_t value, unsigned int base, unsigned int width,
    bool zero_pad, bool uppercase, bool negative) {

  char digits[65];
  unsigned int count = 0U;
  const char *alphabet = uppercase ?
      "0123456789ABCDEF" : "0123456789abcdef";

  do {
    digits[count++] = alphabet[value % base];
    value /= base;
  } while (value);

  unsigned int total = count + (negative ? 1U : 0U);
  unsigned int padding = width > total ? width - total : 0U;

  if (negative && zero_pad && !output('-', context))
    return false;

  while (padding--) {
    if (!output(zero_pad ? '0' : ' ', context))
      return false;
  }

  if (negative && !zero_pad && !output('-', context))
    return false;

  while (count)
    if (!output(digits[--count], context))
      return false;
  return true;
}

static uint64_t signed_magnitude(int64_t value) {
  if (value >= 0)
    return (uint64_t)value;

  // Avoid negating INT64_MIN in signed arithmetic.
  return (uint64_t)(-(value + 1)) + 1U;
}

bool format_vprintf_checked(format_checked_putc_fn output, void *context,
    const char *fmt, va_list args) {

  if (!output || !fmt)
    return false;

  while (*fmt) {
    if (*fmt != '%') {
      if (!output(*fmt++, context))
        return false;
      continue;
    }

    fmt++;

    if (*fmt == '%') {
      if (!output('%', context))
        return false;
      fmt++;
      continue;
    }

    if (*fmt == '\0') {
      if (!output('%', context))
        return false;
      break;
    }

    bool zero_pad = false;
    unsigned int width = 0U;
    if (*fmt == '0') {
      zero_pad = true;
      fmt++;
    }

    while (*fmt >= '0' && *fmt <= '9') {
      unsigned int digit = (unsigned int)(*fmt++ - '0');
      // Cap padding so invalid formats cannot produce
      // an unbounded amount of output.
      if (width < 256U)
        width = width * 10U + digit;

      if (width > 256U)
        width = 256U;
    }

    unsigned int length = 0U;
    if (*fmt == 'l') {
      length = 1U;
      fmt++;

      if (*fmt == 'l') {
        length = 2U;
        fmt++;
      }
    } else if (*fmt == 'z') {
      length = 3U;
      fmt++;
    }

    char specifier = *fmt;
    if (specifier == '\0')
      break;

    fmt++;

    if (specifier == 's' && length == 0U) {
      if (!put_string(output, context, va_arg(args, const char *)))
        return false;
      continue;
    }

    if (specifier == 'c' && length == 0U) {
      if (!output((char)va_arg(args, int), context))
        return false;
      continue;
    }

    if (specifier == 'p' && length == 0U) {
      uintptr_t value = (uintptr_t)va_arg(args, void *);

      if (!put_string(output, context, "0x") ||
          !put_number(output, context, (uint64_t)value, 16U,
              2U * sizeof(void *), true, false, false))
        return false;
      continue;
    }

    if (specifier == 'd' || specifier == 'i') {
      int64_t value;

      if (length == 2U)
        value = va_arg(args, long long);
      else if (length == 1U)
        value = va_arg(args, long);
      else if (length == 3U)
        value = va_arg(args, ptrdiff_t);
      else
        value = va_arg(args, int);

      if (!put_number(output, context, signed_magnitude(value),
              10U, width, zero_pad, false, value < 0))
        return false;
      continue;
    }

    if (specifier == 'u' || specifier == 'x' || specifier == 'X') {
      uint64_t value;

      if (length == 2U)
        value = va_arg(args, unsigned long long);
      else if (length == 1U)
        value = va_arg(args, unsigned long);
      else if (length == 3U)
        value = va_arg(args, size_t);
      else
        value = va_arg(args, unsigned int);

      unsigned int base = specifier == 'u' ? 10U : 16U;
      if (!put_number(output, context, value, base, width,
              zero_pad, specifier == 'X', false))
        return false;
      continue;
    }

    // Unsupported conversion. Display a visible marker
    // instead of silently discarding the format error.
    if (!put_string(output, context, "%?"))
      return false;
  }
  return true;
}

// Preserve the kernel callback contract without duplicating formatting.
typedef struct {
  format_putc_fn output;
  void *context;
} trusted_output_t;

static bool trusted_putc(char c, void *context) {
  trusted_output_t *sink = context;
  sink->output(c, sink->context);
  return true;
}

void format_vprintf(format_putc_fn output, void *context,
    const char *fmt, va_list args) {
  if (!output || !fmt)
    return;
  trusted_output_t sink = {output, context};
  (void)format_vprintf_checked(trusted_putc, &sink, fmt, args);
}
