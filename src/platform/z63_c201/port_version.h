#ifndef FX_Z63_PORT_VERSION_H
#define FX_Z63_PORT_VERSION_H

#include <stdint.h>
#include "fenestra_card_payload.h"
#include "fenestra_weak.h"

#ifndef FX_Z63_PORT_VERSION
#define FX_Z63_PORT_VERSION "dev"
#endif

FX_WEAK_DECL(uint32_t, fx_z63_loader_abi, (void));
FX_WEAK_DECL(uint32_t, fx_z63_loader_version, (void));

static inline uint32_t fx_z63_ver_append_cstr(char *out, uint32_t pos, uint32_t cap,
                                              const char *src) {
    if (!out || !cap) return 0u;
    while (src && *src && pos + 1u < cap)
        out[pos++] = *src++;
    out[pos] = '\0';
    return pos;
}

static inline uint32_t fx_z63_ver_append_u32(char *out, uint32_t pos, uint32_t cap,
                                             uint32_t val) {
    char digits[12];
    uint32_t n = 0u;
    do {
        digits[n++] = (char)('0' + (val % 10u));
        val /= 10u;
    } while (val && n < sizeof(digits));
    while (n && pos + 1u < cap)
        out[pos++] = digits[--n];
    if (cap) out[pos] = '\0';
    return pos;
}

static inline uint32_t fx_z63_format_loader_version(uint32_t abi, uint32_t packed,
                                                    char *out, uint32_t cap,
                                                    int menu_style) {
    uint32_t pos = 0u;
    if (!out || !cap) return 0u;
    out[0] = '\0';
    if (packed != 0u) {
        uint32_t maj = FX_LOADER_VERSION_MAJOR(packed);
        uint32_t min = FX_LOADER_VERSION_MINOR(packed);
        uint32_t pat = FX_LOADER_VERSION_PATCH(packed);
        uint32_t pre = FX_LOADER_VERSION_PRE(packed);
        pos = fx_z63_ver_append_cstr(out, pos, cap, "v");
        pos = fx_z63_ver_append_u32(out, pos, cap, maj);
        pos = fx_z63_ver_append_cstr(out, pos, cap, ".");
        pos = fx_z63_ver_append_u32(out, pos, cap, min);
        pos = fx_z63_ver_append_cstr(out, pos, cap, ".");
        pos = fx_z63_ver_append_u32(out, pos, cap, pat);
        if (pre >= 1u && pre <= 63u) {
            pos = fx_z63_ver_append_cstr(out, pos, cap, "-alpha.");
            pos = fx_z63_ver_append_u32(out, pos, cap, pre);
        } else if (pre >= 64u && pre <= 127u) {
            pos = fx_z63_ver_append_cstr(out, pos, cap, "-beta.");
            pos = fx_z63_ver_append_u32(out, pos, cap, pre - 64u);
        } else if (pre >= 128u && pre <= 191u) {
            pos = fx_z63_ver_append_cstr(out, pos, cap, "-rc.");
            pos = fx_z63_ver_append_u32(out, pos, cap, pre - 128u);
        }
        return pos;
    }
    if (abi != 0u) {
        pos = fx_z63_ver_append_cstr(out, pos, cap, menu_style ? "ABI " : "abi");
        pos = fx_z63_ver_append_u32(out, pos, cap, abi);
        return pos;
    }
    return menu_style ? 0u : fx_z63_ver_append_cstr(out, pos, cap, "unknown");
}

static inline uint32_t fx_z63_current_loader_version_str(char *out, uint32_t cap,
                                                         int menu_style) {
    uint32_t abi = FX_WEAK_HOOK_PRESENT(fx_z63_loader_abi) ? fx_z63_loader_abi() : 0u;
    uint32_t packed = FX_WEAK_HOOK_PRESENT(fx_z63_loader_version) ? fx_z63_loader_version() : 0u;
    return fx_z63_format_loader_version(abi, packed, out, cap, menu_style);
}

#endif
