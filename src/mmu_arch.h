#pragma once
#include "mmu.h"

#ifdef __aarch64__
#define MMU_ARCH_INLINE __attribute__((always_inline)) static inline
MMU_ARCH_INLINE uint64_t mmu_arch_lock(void) {
  uint64_t f;
  __asm__ volatile("mrs %0, daif\nmsr daifset, #0xf" : "=r"(f) : : "memory");
  return f;
}

MMU_ARCH_INLINE void mmu_arch_unlock(uint64_t f) {
  __asm__ volatile("msr daif, %0" : : "r"(f) : "memory");
}

MMU_ARCH_INLINE void mmu_arch_info(mmu_info_t *i) {
  if (!i)
    return;
  __asm__ volatile("mrs %0,id_aa64mmfr0_el1" : "=r"(i->id_aa64mmfr0));
  __asm__ volatile("mrs %0,sctlr_el1" : "=r"(i->sctlr));
  __asm__ volatile("mrs %0,tcr_el1" : "=r"(i->tcr));
  __asm__ volatile("mrs %0,mair_el1" : "=r"(i->mair));
  __asm__ volatile("mrs %0,ttbr0_el1" : "=r"(i->ttbr0));
  __asm__ volatile("mrs %0,ttbr1_el1" : "=r"(i->ttbr1));
}

MMU_ARCH_INLINE bool mmu_arch_enabled(void) {
  uint64_t sctlr;
  __asm__ volatile("mrs %0, sctlr_el1" : "=r"(sctlr));
  return (sctlr & 1U) != 0;
}

MMU_ARCH_INLINE uint64_t mmu_arch_features(void) {
  uint64_t features;
  __asm__ volatile("mrs %0, id_aa64mmfr0_el1" : "=r"(features));
  return features;
}

MMU_ARCH_INLINE paddr_t mmu_arch_root(void) {
  uint64_t root;
  __asm__ volatile("mrs %0, ttbr0_el1" : "=r"(root));
  return root;
}

MMU_ARCH_INLINE void mmu_arch_replace(uint64_t value, bool high) {
  __asm__ volatile("dsb sy" : : : "memory");
  if (high)
    __asm__ volatile("msr ttbr1_el1,%0" : : "r"(value) : "memory");
  else
    __asm__ volatile("msr ttbr0_el1,%0" : : "r"(value) : "memory");
  __asm__ volatile("isb\ntlbi vmalle1\ndsb sy\nisb" : : : "memory");
}

MMU_ARCH_INLINE uint64_t mmu_arch_translate(uint64_t va, bool write,
    bool user) {
  uint64_t par;
  if (user && write)
    __asm__ volatile("at s1e0w,%1\nisb\nmrs %0,par_el1"
        : "=r"(par) : "r"(va) : "memory");
  else if (user)
    __asm__ volatile("at s1e0r,%1\nisb\nmrs %0,par_el1"
        : "=r"(par) : "r"(va) : "memory");
  else if (write)
    __asm__ volatile("at s1e1w,%1\nisb\nmrs %0,par_el1"
        : "=r"(par) : "r"(va) : "memory");
  else
    __asm__ volatile("at s1e1r,%1\nisb\nmrs %0,par_el1"
        : "=r"(par) : "r"(va) : "memory");
  return par;
}
MMU_ARCH_INLINE void mmu_arch_context(uint64_t *sp, uint64_t *pc,
    uint64_t *el, uint64_t *sel, uint64_t *vbar) {
  __asm__ volatile("mov %0,sp\nadr %1,.\nmrs %2,CurrentEL\n"
      "mrs %3,SPSel\nmrs %4,vbar_el1"
      : "=r"(*sp), "=r"(*pc), "=r"(*el), "=r"(*sel), "=r"(*vbar));
}
#undef MMU_ARCH_INLINE
#else
// Native hardware boundary; production initialization/validation is shared.
uint64_t mmu_arch_lock(void);
void mmu_arch_unlock(uint64_t flags);
void mmu_arch_info(mmu_info_t *info);
bool mmu_arch_enabled(void);
uint64_t mmu_arch_features(void);
paddr_t mmu_arch_root(void);
void mmu_arch_replace(uint64_t value, bool high);
uint64_t mmu_arch_translate(uint64_t va, bool write, bool user);
void mmu_arch_context(uint64_t *sp, uint64_t *pc, uint64_t *el,
    uint64_t *sel, uint64_t *vbar);
#endif
