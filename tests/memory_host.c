// SPDX-License-Identifier: MIT
// Tests call renamed symbols compiled from common/memory.c. Host libc and
// compiler builtins cannot supply these four entry points.
#include <assert.h>
#include <stddef.h>
#include <stdio.h>

void *orgos_memset(void *, int, size_t);
void *orgos_memcpy(void *, const void *, size_t);
void *orgos_memmove(void *, const void *, size_t);
int orgos_memcmp(const void *, const void *, size_t);

static unsigned char source[2048], dest[2048], expected[2048], saved[2048];
static unsigned int cases;

static void pattern(unsigned char *p, unsigned int salt) {
  for (size_t i = 0; i < 2048; i++)
    p[i] = (unsigned char)(i * 37U + (i >> 4) + salt);
}

static void same(const unsigned char *a, const unsigned char *b) {
  for (size_t i = 0; i < 2048; i++)
    assert(a[i] == b[i]);
}

int main(void) {
  const size_t lengths[] = {0, 1, 2, 3, 7, 8, 15, 16, 31, 64, 255, 1024};
  const int values[] = {0, 1, -1, -257, 0x1234};
  for (size_t n = 0; n < sizeof(lengths) / sizeof(lengths[0]); n++) {
    size_t length = lengths[n];
    for (size_t offset = 0; offset < 16; offset++) {
      for (size_t v = 0; v < sizeof(values) / sizeof(values[0]); v++) {
        pattern(dest, 19); pattern(expected, 19);
        for (size_t i = 0; i < length; i++)
          expected[32 + offset + i] = (unsigned char)values[v];
        assert(orgos_memset(dest + 32 + offset, values[v], length) ==
               dest + 32 + offset);
        same(dest, expected);
        cases++;
      }
      for (size_t other = 0; other < 16; other++) {
        pattern(source, 5); pattern(saved, 5);
        pattern(dest, 19); pattern(expected, 19);
        for (size_t i = 0; i < length; i++)
          expected[32 + offset + i] = source[32 + other + i];
        assert(orgos_memcpy(dest + 32 + offset, source + 32 + other,
                            length) == dest + 32 + offset);
        same(dest, expected); same(source, saved);
        // memmove uses a snapshot oracle for both directions and identity.
        const size_t starts[] = {32 + offset, 33 + offset, 31 + offset, 512};
        for (size_t k = 0; k < 4; k++) {
          pattern(dest, 11); pattern(expected, 11); pattern(saved, 11);
          for (size_t i = 0; i < length; i++)
            expected[starts[k] + i] = saved[32 + other + i];
          assert(orgos_memmove(dest + starts[k], dest + 32 + other, length)
                 == dest + starts[k]);
          same(dest, expected);
          cases++;
        }
        cases++;
      }
    }
    // Every differing position is observed, with high-bit unsigned bytes.
    for (size_t i = 0; i < length; i++) {
      pattern(source, 3); pattern(dest, 3);
      source[16 + i] = 0x80; dest[16 + i] = 0x7f;
      int forward = orgos_memcmp(source + 16, dest + 16, length);
      int backward = orgos_memcmp(dest + 16, source + 16, length);
      assert(forward == 1 && backward == -1); // Existing byte subtraction.
      // A later difference of opposite sign must not change the verdict.
      if (i + 1 < length) {
        source[16 + i + 1] = 0;
        dest[16 + i + 1] = 255;
        assert(orgos_memcmp(source + 16, dest + 16, length) == 1);
      }
      for (size_t j = 0; j < 2048; j++) {
        saved[j] = source[j]; expected[j] = dest[j];
      }
      orgos_memcmp(source + 16, dest + 16, length);
      same(source, saved); same(dest, expected);
      cases++;
    }
    pattern(source, 27); pattern(dest, 27);
    assert(orgos_memcmp(source + 1, dest + 1, length) == 0);
    assert(orgos_memcmp(source + 1, source + 1, length) == 0);
    cases++;
  }
  // Zero lengths use valid pointers, including valid one-past markers.
  assert(orgos_memset(dest + 2048, -1, 0) == dest + 2048);
  assert(orgos_memcpy(dest + 2048, source + 2048, 0) == dest + 2048);
  assert(orgos_memmove(dest + 2048, source + 2048, 0) == dest + 2048);
  assert(orgos_memcmp(dest + 2048, source + 2048, 0) == 0);
  printf("PASS: %u common-source native memory cases; guards, overlap, "
         "unsigned bytes, pointer identity and zero lengths\n", cases);
  return 0;
}
