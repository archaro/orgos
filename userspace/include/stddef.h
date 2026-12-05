// SPDX-License-Identifier: MIT
// OrgOS-owned GNU17 interface; see docs/freestanding-support.md.
#pragma once

typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
typedef __WCHAR_TYPE__ wchar_t;

// The target's greatest supported type alignment also covers long double
// and __int128. No floating-point value or executable operation is needed.
typedef struct {
  _Alignas(__BIGGEST_ALIGNMENT__)
  unsigned char __storage[__BIGGEST_ALIGNMENT__];
} max_align_t;

#define NULL ((void *)0)
#define offsetof(type, member) __builtin_offsetof(type, member)
