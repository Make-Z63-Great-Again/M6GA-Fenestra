#ifndef FENESTRA_WEAK_H
#define FENESTRA_WEAK_H

#include <stdint.h>

/*
 * Portable optional-hook declarations and presence checks.
 *
 * ELF targets (the AArch64 port and Linux hosts) and MinGW use weak linker
 * symbols: a missing weak definition resolves to NULL and FX_WEAK_HOOK_PRESENT
 * tests that directly. MSVC-target COFF links (clang/clang-cl on Windows)
 * reject multiple weak-extern references to the same name unless every object
 * agrees on one default symbol (LNK1227). For that target, declare references
 * as ordinary externs, map unresolved names to one shared COMDAT marker with
 * /alternatename, and compare against the marker address. A weak or strong
 * definition still overrides the alternate, so presence/absence matches ELF.
 *
 * FX_WEAK_DEF covers a weak fallback definition. On COFF, several TUs may
 * define the same fallback (the ELF linker accepts duplicate weak
 * definitions). Every TU emits a COMDAT "any" fallback under one shared
 * impl name and resolves the public name to it with /alternatename, so
 * duplicates coalesce and a strong definition still wins.
 */

#if defined(_MSC_VER)
extern inline void fx_weak_hook_absent(void) {}
static inline uintptr_t fx_weak_hook_absent_addr(void) {
    void (*volatile fn)(void) = fx_weak_hook_absent;
    return (uintptr_t)fn;
}
#define FX_WEAK_HOOK_PRESENT(name) ((uintptr_t)(name) != fx_weak_hook_absent_addr())
#define FX_WEAK_DECL(ret, name, params) \
    ret name params; \
    __pragma(comment(linker, "/alternatename:" #name "=fx_weak_hook_absent"))
#define FX_WEAK_DEF(ret, name, params) \
    extern ret name params; \
    __pragma(comment(linker, "/alternatename:" #name "=fx_weak_impl_" #name)) \
    extern inline ret fx_weak_impl_##name params
#else
#define FX_WEAK_HOOK_PRESENT(name) ((name) != 0)
#define FX_WEAK_DECL(ret, name, params) ret name params __attribute__((weak))
#define FX_WEAK_DEF(ret, name, params) __attribute__((weak)) ret name params
#endif

#endif
