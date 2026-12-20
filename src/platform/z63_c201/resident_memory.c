#include "port.h"
#include "card_boot_profile.h"
#include "card_boot_native.h"
#include "fenestra_card_payload.h"
#include "fenestra_module.h"
#include "native_translation_impl.h"
#include "fenestra_translation.h"

#define PORT_NATIVE(address, type) ((type)(uintptr_t)(address))
#define PORT_PHYS_MASK UINT64_C(0x0000fffffffff000)
#ifndef FX_BOOT_DDR_MIN
#define FX_BOOT_DDR_MIN UINT64_C(0xa00000000)
#endif
#ifndef FX_BOOT_DDR_MAX
#define FX_BOOT_DDR_MAX UINT64_C(0xa80000000)
#endif

static int port_ddr_physical(uint64_t physical) {
    return physical >= FX_BOOT_DDR_MIN && physical < FX_BOOT_DDR_MAX;
}

#if defined(__aarch64__)
static void rollback_pages(uintptr_t base, uint32_t limit, uint32_t original) {
    for (uint32_t off = 0u; off < limit; off += FX_BOOT_PAGE) {
        uintptr_t va = base + off;
        uint64_t translated = fx_translation_probe(va, FX_TRANSLATE_EL1_READ);
        uint64_t physical = translated & PORT_PHYS_MASK;
        if ((translated & 1u) || !port_ddr_physical(physical))
            continue;
        if (PORT_NATIVE(FX_BOOT_UNMAP, int32_t (*)(uintptr_t, uint64_t))(va, FX_BOOT_PAGE) == 0)
            (void)PORT_NATIVE(FX_BOOT_MAP, int32_t (*)(uintptr_t, uint64_t, uint64_t, uint32_t))(
                va, FX_BOOT_PAGE, physical, original);
    }
    fx_card_boot_invalidate_tlb();
}
#endif

/* Keep non-executable native data at the strongest permission the module
 * requested. This is Port-owned so the existing boot loader stays untouched. */
FxResult fx_z63_resident_protect_data(uintptr_t base, uint32_t bytes, uint32_t writable) {
    if (!base || !bytes || writable > 1u || ((base | bytes) & (FX_BOOT_PAGE - 1u)) ||
        base > UINTPTR_MAX - bytes)
        return FX_ARGUMENT;
#if !defined(__aarch64__)
    return FX_CAPABILITY;
#else
    uint32_t original = 0u;
    uint32_t desired = 0u;
    int changed = 0;
    for (uint32_t off = 0u; off < bytes; off += FX_BOOT_PAGE) {
        uint64_t translated = fx_translation_probe(base + off, FX_TRANSLATE_EL1_READ);
        if ((translated & 1u) || !port_ddr_physical(translated & PORT_PHYS_MASK))
            return FX_CAPABILITY;
        uint32_t attr = 0u;
        if (PORT_NATIVE(FX_BOOT_ATTRIBUTES, int32_t (*)(uintptr_t, uint32_t *))(base + off, &attr))
            return FX_CAPABILITY;
        if (!off) {
            original = attr;
            desired = (original & ~3u) | (writable ? 0u : 1u);
        } else if ((attr & ~3u) != (original & ~3u)) {
            return FX_CAPABILITY;
        }
        if ((attr & 3u) != (desired & 3u))
            changed = 1;
    }
    if (!changed) {
        for (uint32_t off = 0u; off < bytes; off += FX_BOOT_PAGE) {
            if (fx_translation_probe(base + off, FX_TRANSLATE_EL1_READ) & 1u)
                return FX_CAPABILITY;
            uint32_t write_fault = (uint32_t)(fx_translation_probe(base + off, FX_TRANSLATE_EL1_WRITE) & 1u);
            if (write_fault != (writable ? 0u : 1u))
                return FX_CAPABILITY;
        }
        return FX_OK;
    }
    fx_card_boot_clean(base, bytes);
    for (uint32_t off = 0u; off < bytes; off += FX_BOOT_PAGE) {
        uintptr_t va = base + off;
        uint64_t translated = fx_translation_probe(va, FX_TRANSLATE_EL1_READ);
        uint64_t physical = translated & PORT_PHYS_MASK;
        if ((translated & 1u) || !port_ddr_physical(physical))
            return FX_CAPABILITY;
        if (PORT_NATIVE(FX_BOOT_UNMAP, int32_t (*)(uintptr_t, uint64_t))(va, FX_BOOT_PAGE)) {
            rollback_pages(base, off, original);
            return FX_IO;
        }
        if (PORT_NATIVE(FX_BOOT_MAP, int32_t (*)(uintptr_t, uint64_t, uint64_t, uint32_t))(
                va, FX_BOOT_PAGE, physical, desired)) {
            (void)PORT_NATIVE(FX_BOOT_MAP, int32_t (*)(uintptr_t, uint64_t, uint64_t, uint32_t))(
                va, FX_BOOT_PAGE, physical, original);
            rollback_pages(base, off, original);
            return FX_IO;
        }
    }
    fx_card_boot_invalidate_tlb();
    for (uint32_t off = 0u; off < bytes; off += FX_BOOT_PAGE) {
        uint32_t attr = 0u;
        if (fx_translation_probe(base + off, FX_TRANSLATE_EL1_READ) & 1u) {
            rollback_pages(base, bytes, original);
            return FX_CAPABILITY;
        }
        uint32_t write_fault = (uint32_t)(fx_translation_probe(base + off, FX_TRANSLATE_EL1_WRITE) & 1u);
        if (write_fault != (writable ? 0u : 1u) ||
            PORT_NATIVE(FX_BOOT_ATTRIBUTES, int32_t (*)(uintptr_t, uint32_t *))(base + off, &attr) ||
            (attr & 3u) != (desired & 3u)) {
            rollback_pages(base, bytes, original);
            return FX_CAPABILITY;
        }
    }
    return FX_OK;
#endif
}
