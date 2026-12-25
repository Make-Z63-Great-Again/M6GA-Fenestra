#ifndef FENESTRA_Z63_C201_ADDRS_H
#define FENESTRA_Z63_C201_ADDRS_H

#include <stdint.h>

/* Verified Nikon Z6III C2.01 live RAM / ROM addresses for font & locale.
 * Kept strictly in this camera-private header so R-ARCH-11 sees zero raw
 * firmware addresses in Port .c logic. */
#define Z63_C201_FONT_PTRS_SLOT  UINT64_C(0x0A0305F958)
#define Z63_C201_FONT_SIZES_SLOT UINT64_C(0x0A0305F960)
#define Z63_C201_STOCK_FONT_PTRS UINT64_C(0x42E99C88)
#define Z63_C201_STOCK_FONT_SIZES UINT64_C(0x42E99D48)
#define Z63_C201_FONT_CACHE_BASE UINT64_C(0x0A02FC0D80)
#define Z63_C201_LOCALE_ADDR     UINT64_C(0x0A0305F8B0)

enum {
    Z63_FONT_TABLE_ENTRIES = 24u,
    Z63_FONT_FID_ZH_CN = 2u,
    Z63_FONT_CACHE_MAX = 24u,
    Z63_FONT_CACHE_SAFE_LIMIT = 23u,
    Z63_FONT_HIF_MIN_BYTES = 52u,
    Z63_FONT_HIF_MAX_BYTES = 4u * 1024u * 1024u,
    Z63_FONT_BLOCK_MAGIC = 0x5A48464Eu
};

#define Z63_FONT_REL_PATH "FONTS\\ZH_CN.HIF"

#endif
