#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "video_orientation.h"

static uint64_t stock_copy(uint64_t to, uint64_t from, uint64_t bytes) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint64_t (*)(uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_ORIENT_STOCK_COPY)(to, from, bytes);
#else
    (void)to; (void)from; (void)bytes;
    return 0u;
#endif
}

static uint64_t stock_close(uint64_t writer) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint64_t (*)(uint64_t))(uintptr_t)Z63_ORIENT_STOCK_CLOSE)(writer);
#else
    (void)writer;
    return 0u;
#endif
}

uint32_t fx_orientation_place(void) {
    const uint32_t a = fw_route(Z63_ORIENT_SAMPLE_SITE, Z63_ORIENT_SAMPLE_STOCK);
    const uint32_t b = fw_route(Z63_ORIENT_COPY_SITE, Z63_ORIENT_COPY_STOCK);
    const uint32_t c = fw_route(Z63_ORIENT_CLOSE_SITE, Z63_ORIENT_CLOSE_STOCK);
    return a ? a : b ? b : c;
}

uint32_t fx_orientation_posture(void) {
    static const uint8_t meaning[] = {POSTURE_LEVEL, POSTURE_NEEDS_CCW90, POSTURE_NEEDS_CW90, POSTURE_UPSIDE_DOWN};
    if (FW_AT(uint8_t, Z63_ORIENT_POSTURE_VALID) != 1u) return POSTURE_UNKNOWN;
    const uint32_t value = FW_AT(uint32_t, Z63_ORIENT_POSTURE_WORD);
    return value < sizeof(meaning) ? meaning[value] : POSTURE_UNKNOWN;
}

void fx_z63_orientation_sample(uint64_t writer) {
    if (!fx_z63_service_master_allowed()) return;
    fx_orientation_sample(writer);
}

uint64_t fx_z63_orientation_copy(uint64_t to, uint64_t from, uint64_t bytes, uint64_t writer) {
    if (!fx_z63_service_master_allowed()) return stock_copy(to, from, bytes);
    if ((uint32_t)bytes == FX_ORIENTATION_MATRIX_BYTES && writer && !(writer & 3u) && from) {
        const uint32_t width = FW_AT(uint32_t, writer + 0x518u);
        const uint32_t height = FW_AT(uint32_t, writer + 0x51cu);
        uint8_t buf[FX_ORIENTATION_MATRIX_BYTES];
        if (fx_orientation_build_matrix(writer, (const uint8_t *)(uintptr_t)from, width, height, buf))
            return stock_copy(to, (uint64_t)(uintptr_t)buf, bytes);
    }
    return stock_copy(to, from, bytes);
}

uint64_t fx_z63_orientation_close(uint64_t writer) {
    fx_orientation_close(writer);
    return stock_close(writer);
}

const FxZ63ModuleService fx_z63_orientation_service = {.call = fx_orientation_call, .stop = fx_orientation_stop};
