/* camera.video.orientation v1 on the Z6III C2.01; the service itself is src/services/video_orientation.c.
 *
 * One firmware place: the call at 0x40cf15fc. The movie writer copies the 36
 * bytes of the video track's tkhd matrix there; its other 140 calls of the same
 * copy function are left alone. */
#include "services.h"
#include "firmware.h"
#include "services/video_orientation.h"

uint32_t fx_orientation_place(void) { return fw_route(UINT64_C(0x40cf15fc), UINT32_C(0x97ffd199)); }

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

extern uint64_t fx_z63_orientation_stock_copy(uint64_t, uint64_t, uint64_t);
/* Runs in the movie writer's task instead of the call of the copy function. */
uint64_t fx_z63_orientation_copy(uint64_t to, uint64_t from, uint64_t bytes)
{
    const uint8_t *matrix = (uint32_t)bytes == FX_ORIENTATION_MATRIX_BYTES ? fx_orientation_matrix() : 0;
    return fx_z63_orientation_stock_copy(to, matrix ? (uint64_t)(uintptr_t)matrix : from, bytes);
}

const FxZ63ModuleService fx_z63_orientation_service = {.call = fx_orientation_call, .stop = fx_orientation_stop};
