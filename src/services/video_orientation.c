#include "video_orientation.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

/* The standard rotations of ISO/IEC 14496-12: a b u / c d v / tx ty w, big
 * endian, 16.16 with u v w in 2.30. Index: ORIENTATION_... - 1. */
static const uint8_t matrices[3][FX_ORIENTATION_MATRIX_BYTES] = {
    {0,0,0,0, 0,1,0,0, 0,0,0,0,  0xff,0xff,0,0, 0,0,0,0, 0,0,0,0,  0,0,0,0, 0,0,0,0, 0x40,0,0,0},
    {0,0,0,0, 0xff,0xff,0,0, 0,0,0,0,  0,1,0,0, 0,0,0,0, 0,0,0,0,  0,0,0,0, 0,0,0,0, 0x40,0,0,0},
    {0xff,0xff,0,0, 0,0,0,0, 0,0,0,0,  0,0,0,0, 0xff,0xff,0,0, 0,0,0,0,  0,0,0,0, 0,0,0,0, 0x40,0,0,0},
};
static _Atomic uint32_t direction;

static uint32_t posture(void)
{
    const uint32_t value = fx_orientation_posture();
    return value < POSTURE_UNKNOWN ? value : POSTURE_UNKNOWN;
}

const uint8_t *fx_orientation_matrix(void)
{
    static const uint8_t wanted[] = {[POSTURE_LEVEL] = ORIENTATION_OFF, [POSTURE_NEEDS_CCW90] = ORIENTATION_CCW90,
        [POSTURE_NEEDS_CW90] = ORIENTATION_CW90, [POSTURE_UPSIDE_DOWN] = ORIENTATION_180,
        [POSTURE_UNKNOWN] = ORIENTATION_OFF};
    uint32_t turn = atomic_load_explicit(&direction, memory_order_acquire);
    if (turn == ORIENTATION_AUTO) turn = wanted[posture()];
    return turn >= ORIENTATION_CW90 && turn <= ORIENTATION_180 ? matrices[turn - 1u] : 0;
}

FxResult fx_orientation_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    OrientationStatus status = {.reason = fx_orientation_place()};
    if (op == ORIENTATION_SET) {
        OrientationSet set;
        if (q->bytes != sizeof(set)) return FX_ARGUMENT;
        memcpy(&set, q->data, sizeof(set));
        if (set.reserved || set.direction > ORIENTATION_AUTO) return FX_ARGUMENT;
        if (status.reason != ORIENTATION_READY) return FX_STATE;
        atomic_store_explicit(&direction, set.direction, memory_order_release);
    } else if (op != ORIENTATION_STATUS || q->bytes) return FX_ARGUMENT;
    status.direction = atomic_load_explicit(&direction, memory_order_acquire);
    status.posture = posture();
    memcpy(a->data, &status, sizeof(status));
    a->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

void fx_orientation_stop(void) { atomic_store_explicit(&direction, ORIENTATION_OFF, memory_order_release); }
