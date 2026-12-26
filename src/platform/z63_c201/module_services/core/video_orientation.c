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
enum { MAX_WRITERS = 8u };
/* Writer IDs are four-byte aligned. Publish the sampled turn with its ID. */
#define DIR_MASK UINT64_C(3)
_Static_assert(ORIENTATION_180 <= DIR_MASK, "sampled direction fits the writer tag");
static _Atomic uint32_t direction;
static _Atomic uint64_t writers[MAX_WRITERS];

static void wr_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)((v >> 24u) & 0xffu);
    p[1] = (uint8_t)((v >> 16u) & 0xffu);
    p[2] = (uint8_t)((v >> 8u)  & 0xffu);
    p[3] = (uint8_t)(v & 0xffu);
}

static int is_identity_matrix(const uint8_t *m)
{
    static const uint8_t id[FX_ORIENTATION_MATRIX_BYTES] = {
        0,1,0,0, 0,0,0,0, 0,0,0,0,
        0,0,0,0, 0,1,0,0, 0,0,0,0,
        0,0,0,0, 0,0,0,0, 0x40,0,0,0
    };
    return memcmp(m, id, sizeof(id)) == 0;
}

static uint32_t posture(void)
{
    const uint32_t value = fx_orientation_posture();
    return value < POSTURE_UNKNOWN ? value : POSTURE_UNKNOWN;
}

static uint32_t resolve_dir(uint32_t mode)
{
    static const uint8_t wanted[] = {[POSTURE_LEVEL] = ORIENTATION_OFF, [POSTURE_NEEDS_CCW90] = ORIENTATION_CCW90,
        [POSTURE_NEEDS_CW90] = ORIENTATION_CW90, [POSTURE_UPSIDE_DOWN] = ORIENTATION_180,
        [POSTURE_UNKNOWN] = ORIENTATION_OFF};
    if (mode == ORIENTATION_AUTO) return wanted[posture()];
    return mode >= ORIENTATION_CW90 && mode <= ORIENTATION_180 ? mode : ORIENTATION_OFF;
}

const uint8_t *fx_orientation_matrix(void)
{
    const uint32_t turn = resolve_dir(atomic_load_explicit(&direction, memory_order_acquire));
    return turn >= ORIENTATION_CW90 && turn <= ORIENTATION_180 ? matrices[turn - 1u] : 0;
}

void fx_orientation_sample(uint64_t writer)
{
    if (!writer || (writer & DIR_MASK)) return;
    for (uint32_t i = 0u; i < MAX_WRITERS; ++i)
        if ((atomic_load(&writers[i]) & ~DIR_MASK) == writer) return;
    const uint32_t dir = resolve_dir(atomic_load_explicit(&direction, memory_order_acquire));
    for (uint32_t i = 0u; i < MAX_WRITERS; ++i) {
        uint64_t empty = 0u;
        if (atomic_compare_exchange_strong(&writers[i], &empty, writer | dir) ||
            (empty & ~DIR_MASK) == writer) return;
    }
    /* Keep active recordings intact. An untracked writer keeps its stock matrix. */
}

void fx_orientation_close(uint64_t writer)
{
    if (!writer || (writer & DIR_MASK)) return;
    for (uint32_t i = 0u; i < MAX_WRITERS; ++i) {
        uint64_t slot = atomic_load(&writers[i]);
        if ((slot & ~DIR_MASK) == writer)
            (void)atomic_compare_exchange_strong(&writers[i], &slot, 0u);
    }
}

int fx_orientation_build_matrix(uint64_t writer, const uint8_t *from,
                                uint32_t width, uint32_t height,
                                uint8_t out[FX_ORIENTATION_MATRIX_BYTES])
{
    if (!writer || (writer & DIR_MASK) || !from || !out) return 0;
    if (width == 0u || height == 0u || width > 32767u || height > 32767u) return 0;
    uint32_t dir = ORIENTATION_OFF;
    for (uint32_t i = 0u; i < MAX_WRITERS; ++i) {
        const uint64_t slot = atomic_load(&writers[i]);
        if ((slot & ~DIR_MASK) == writer) {
            dir = (uint32_t)(slot & DIR_MASK);
            break;
        }
    }
    if (dir < ORIENTATION_CW90 || dir > ORIENTATION_180) return 0;
    if (!is_identity_matrix(from)) return 0;
    memcpy(out, matrices[dir - 1u], FX_ORIENTATION_MATRIX_BYTES);
    const uint32_t w16 = width << 16u;
    const uint32_t h16 = height << 16u;
    if (dir == ORIENTATION_CW90) {
        wr_be32(out + 24u, h16);
    } else if (dir == ORIENTATION_CCW90) {
        wr_be32(out + 28u, w16);
    } else {
        wr_be32(out + 24u, w16);
        wr_be32(out + 28u, h16);
    }
    return 1;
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

void fx_orientation_stop(void)
{
    atomic_store_explicit(&direction, ORIENTATION_OFF, memory_order_release);
    for (uint32_t i = 0u; i < MAX_WRITERS; ++i)
        atomic_store_explicit(&writers[i], 0u, memory_order_release);
}
