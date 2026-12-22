/* Run before the generic route installer commits any word. */
#include "fenestra.h"
#include "fenestra_memory.h"
#include "fenestra_platform.h"
#include "preimage.h"
#include <stdint.h>
#include "fenestra_weak.h"

enum {
    FX_Z63_PREIMAGE_DEFERRED = 1u,
    FX_Z63_PREIMAGE_HOST_VERIFIED = 2u,
};

#define FX_Z63_STAGE6_SAFE_BEGIN UINT64_C(0x41800000)
#define FX_Z63_STAGE6_SAFE_END   UINT64_C(0x451f9000)
#define FX_Z63_FIRMWARE_BEGIN    UINT64_C(0x40160000)
#define FX_Z63_FIRMWARE_END      UINT64_C(0x451f9000)
#define FX_Z63_STAGE6_DDR_BEGIN  UINT64_C(0xa00000000)
#define FX_Z63_STAGE6_DDR_END    UINT64_C(0xa40000000)

extern const FxZ63Preimage fx_z63_item51_preimages[];
extern const FxZ63Preimage fx_z63_raw_precapture_preimages[];
extern const FxZ63Preimage fx_z63_wav_shutter_preimages[];
extern const FxZ63Preimage fx_z63_c6_preimages[];
extern const FxZ63Preimage fx_z63_c24_preimages[];

#if defined(__aarch64__)
extern uint64_t fx_card_boot_translation(uintptr_t address, uint32_t write);

static int preimage_range_mapped(uint64_t address, uint32_t bytes,
                                 int allow_firmware_text) {
    if (!bytes || bytes > UINT32_C(0x100000) || address > UINT64_MAX - bytes)
        return 0;
    uint64_t end = address + bytes;
    int in_range =
        (allow_firmware_text
             ? (address >= FX_Z63_FIRMWARE_BEGIN && end <= FX_Z63_FIRMWARE_END)
             : (address >= FX_Z63_STAGE6_SAFE_BEGIN && end <= FX_Z63_STAGE6_SAFE_END)) ||
        (address >= FX_Z63_STAGE6_DDR_BEGIN && end <= FX_Z63_STAGE6_DDR_END);
    if (!in_range)
        return 0;
    uint64_t last = end - 1u;
    for (uint64_t page = address & ~UINT64_C(4095);; page += UINT64_C(4096)) {
        if (fx_card_boot_translation((uintptr_t)page, 0u) & 1u)
            return 0;
        if (page >= (last & ~UINT64_C(4095)))
            break;
    }
    return 1;
}
#else
FX_WEAK_DECL(int, fx_z63_test_preimage_mapped, (uint64_t address, uint32_t bytes));

static int preimage_range_mapped(uint64_t address, uint32_t bytes,
                                 int allow_firmware_text) {
    (void)allow_firmware_text;
    if (!bytes || bytes > UINT32_C(0x100000) || address > UINT64_MAX - bytes)
        return 0;
    if (FX_WEAK_HOOK_PRESENT(fx_z63_test_preimage_mapped))
        return fx_z63_test_preimage_mapped(address, bytes);
    return 1;
}
#endif

FxResult fx_z63_preimage_check_table(const FxZ63Preimage *item,
                                     int allow_firmware_text) {
    if (!item) return FX_INTEGRITY;
    for (; item->address != 0u; ++item) {
        if (!item->bytes || item->bytes > UINT32_C(0x100000)) return FX_INTEGRITY;
        if (item->flags & FX_Z63_PREIMAGE_DEFERRED) {
            if ((item->flags & FX_Z63_PREIMAGE_HOST_VERIFIED) == 0u)
                return FX_INTEGRITY;
            continue;
        }
        if (!preimage_range_mapped(item->address, item->bytes,
                                   allow_firmware_text))
            return FX_INTEGRITY;
        uint8_t digest[32];
        fx_sha256((const void *)(uintptr_t)item->address, item->bytes, digest);
        if (memcmp(digest, item->digest, sizeof(digest)) != 0) return FX_INTEGRITY;
    }
    return FX_OK;
}

static FxResult check_preimages(const FxZ63Preimage *item) {
    return fx_z63_preimage_check_table(item, 0);
}

FxResult fx_card_port_preimage_check(void) {
    static const FxZ63Preimage * const tables[] = {
        fx_z63_item51_preimages,
        fx_z63_raw_precapture_preimages,
        fx_z63_wav_shutter_preimages,
        fx_z63_c6_preimages,
        fx_z63_c24_preimages,
    };
    for (size_t i = 0u; i < sizeof(tables) / sizeof(tables[0]); ++i) {
        FxResult result = check_preimages(tables[i]);
        if (result != FX_OK) return result;
    }
    return FX_OK;
}
