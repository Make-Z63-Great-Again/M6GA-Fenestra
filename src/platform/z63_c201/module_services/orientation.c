/* camera.video.orientation v1 on the Z6III C2.01; the service itself is src/services/video_orientation.c.
 *
 * Three movie-writer sites:
 *   0x40ce5f54  first-frame write path (records posture at recording start)
 *   0x40cf15fc  tkhd display matrix copy (writes rotated matrix with tx/ty)
 *   0x40cf0878  writer close (releases lock slot) */
#include "services.h"
#include "firmware.h"
#include "services/video_orientation.h"

#define SAMPLE_SITE  UINT64_C(0x40ce5f54)
#define SAMPLE_STOCK UINT32_C(0xb9455e88)
#define COPY_SITE    UINT64_C(0x40cf15fc)
#define COPY_STOCK   UINT32_C(0x97ffd199)
#define CLOSE_SITE   UINT64_C(0x40cf0878)
#define CLOSE_STOCK  UINT32_C(0x94000d5a)

uint32_t fx_orientation_place(void)
{
    const uint32_t a = fw_route(SAMPLE_SITE, SAMPLE_STOCK);
    const uint32_t b = fw_route(COPY_SITE, COPY_STOCK);
    const uint32_t c = fw_route(CLOSE_SITE, CLOSE_STOCK);
    return a ? a : b ? b : c;
}

/* The firmware's posture service (its getter is 0x40c8a4d0): the word counts
 * only while the byte is 1. It keeps the last value while the lens points
 * straight up or down. */
uint32_t fx_orientation_posture(void)
{
    static const uint8_t meaning[] = {POSTURE_LEVEL, POSTURE_NEEDS_CCW90, POSTURE_NEEDS_CW90, POSTURE_UPSIDE_DOWN};
    if (FW_AT(uint8_t, UINT64_C(0xa02f88e70)) != 1u) return POSTURE_UNKNOWN;
    const uint32_t value = FW_AT(uint32_t, UINT64_C(0xa02f88f18));
    return value < sizeof(meaning) ? meaning[value] : POSTURE_UNKNOWN;
}

void fx_z63_orientation_sample(uint64_t writer) {
    if (!fx_z63_service_master_allowed()) return;
    fx_orientation_sample(writer);
}

extern uint64_t fx_z63_orientation_stock_copy(uint64_t, uint64_t, uint64_t);
/* Runs in the movie writer's task instead of the call of the copy function. */
uint64_t fx_z63_orientation_copy(uint64_t to, uint64_t from, uint64_t bytes, uint64_t writer)
{
    if (!fx_z63_service_master_allowed()) return fx_z63_orientation_stock_copy(to, from, bytes);
    if ((uint32_t)bytes == FX_ORIENTATION_MATRIX_BYTES && writer && !(writer & 3u) && from) {
        const uint32_t width = FW_AT(uint32_t, writer + 0x518u);
        const uint32_t height = FW_AT(uint32_t, writer + 0x51cu);
        uint8_t buf[FX_ORIENTATION_MATRIX_BYTES];
        if (fx_orientation_build_matrix(writer, (const uint8_t *)(uintptr_t)from, width, height, buf))
            return fx_z63_orientation_stock_copy(to, (uint64_t)(uintptr_t)buf, bytes);
    }
    return fx_z63_orientation_stock_copy(to, from, bytes);
}

extern uint64_t fx_z63_orientation_stock_close(uint64_t);
uint64_t fx_z63_orientation_close(uint64_t writer)
{
    fx_orientation_close(writer);
    return fx_z63_orientation_stock_close(writer);
}

const FxZ63ModuleService fx_z63_orientation_service = {.call = fx_orientation_call, .stop = fx_orientation_stop};
