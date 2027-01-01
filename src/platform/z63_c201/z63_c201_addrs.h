#ifndef FENESTRA_Z63_C201_ADDRS_H
#define FENESTRA_Z63_C201_ADDRS_H

#include <stdint.h>

#define Z63_C201_SYSC_STATE UINT64_C(0x0A035CEF28)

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

/* Verified Nikon Z6III C2.01 remote-key event entry points and runtime words
 * (matched against host/z63_debug_preimages.py). Checked before every remote
 * key injection and UI navigation; any mismatch forces fail-closed refusal. */
#define Z63_C201_DEBUG_EVENT_GROUP_FN UINT64_C(0x403eddf0)
#define Z63_C201_DEBUG_EVENT_SET_FN   UINT64_C(0x403edebc)
#define Z63_C201_DEBUG_KEY_ENQUEUE_FN UINT64_C(0x403f903c)
#define Z63_C201_CARD_MKDIR_FN        UINT64_C(0x402e68cc)
/* C2.01 exFAT first path component, directory-only branch of the stock resolver. */
#define Z63_C201_EXFAT_PARENT         UINT64_C(0x408ff25c)
#define Z63_C201_FS_GET_SECTOR        UINT64_C(0x40901170)
#define Z63_C201_FS_VOLUME_TABLE      UINT64_C(0xa04d40ca8)
#define Z63_C201_FS_READ_SECTORS      UINT64_C(0x4090d520)
#define Z63_C201_FILE_RESULT          UINT64_C(0xa02fb5de8)
#define Z63_C201_FILE_TRANSLATE       UINT64_C(0x402e4b84)
/* Verified Nikon Z6III C2.01 menu '?' help button condition & icon updater. */
#define Z63_C201_HELP_COND_FN        UINT64_C(0x403c2dbc)
#define Z63_C201_HELP_ICON_UPDATE_FN UINT64_C(0x403c1ba8)

#define Z63_C201_DEBUG_RUNTIME_CHECKS(X) \
    X(0x403eddf0u, 0xd281b500u); \
    X(0x403eddf4u, 0xf2a06840u); \
    X(0x403eddf8u, 0xf2c00140u); \
    X(0x403eddfcu, 0xf2e00000u); \
    X(0x403edebcu, 0xf9400000u); \
    X(0x403edec0u, 0xb4000040u); \
    X(0x403edec4u, 0x142511b7u); \
    X(0x403edec8u, 0xd65f03c0u); \
    X(0x403f903cu, 0xa9bc7bfdu); \
    X(0x403f9040u, 0xa9015ff8u); \
    X(0x403f9044u, 0xa90257f6u); \
    X(0x403f9048u, 0xa9034ff4u); \
    X(0x40d325a0u, 0xf81e0ffeu); \
    X(0x40d325a4u, 0xa9014ff4u); \
    X(0x40d325a8u, 0x2a0103f3u); \
    X(0x40d325acu, 0xaa0003f4u); \
    X(0x4017ffc4u, 0xa9bc67feu); \
    X(0x4017ffc8u, 0xa9015ff8u); \
    X(0x4017ffccu, 0xa90257f6u); \
    X(0x4017ffd0u, 0xa9034ff4u); \
    X(0x40180184u, 0xa9bc67feu); \
    X(0x40180188u, 0xa9015ff8u); \
    X(0x4018018cu, 0xa90257f6u); \
    X(0x40180190u, 0xa9034ff4u)

#endif
