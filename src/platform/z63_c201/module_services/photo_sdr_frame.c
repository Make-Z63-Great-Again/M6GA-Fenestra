/* C2.01 still-photo identity. The storage mode also selects the stock HLG
 * curves. Separate those choices for the exposure which requested SDR HIF.
 * Addresses in this table are comparison keys, never a source of memory reads.
 * No menu polling, allocation, waits or locks within an ISP or writer call. */
#include "photo_sdr_frame.h"
#include <stdatomic.h>

enum { PT_FRAME_SLOTS = 128u, PT_FRAME_BITS = 7u };
#define RESERVED UINT64_MAX
_Static_assert(PT_FRAME_SLOTS == (1u << PT_FRAME_BITS), "token index");

typedef struct {
    _Atomic uint64_t token, color, issued, writer;
    _Atomic uintptr_t context, prepared_job;
    _Atomic uint32_t sequence, combo, ultra;
} Exposure;

static Exposure frames[PT_FRAME_SLOTS];
static _Atomic uint64_t serial;
static _Atomic unsigned live;

static inline uint32_t u32(uintptr_t p, unsigned off)
{
    return *(const volatile uint32_t *)(p + off);
}
static inline uintptr_t pointer(uintptr_t p, unsigned off)
{
    return *(const volatile uintptr_t *)(p + off);
}
static inline unsigned position(uintptr_t p)
{
    return (unsigned)((p >> 8) ^ (p >> 14)) & (PT_FRAME_SLOTS - 1u);
}
static inline Exposure *lookup(uint64_t token)
{
    return &frames[token & (PT_FRAME_SLOTS - 1u)];
}

/* Only the normal C2.01 work queue runs the selected ISP callback.
 * Keep the original storage choice for special processing and composites. */
int pt_sdr_regular(uintptr_t ctx)
{
    const volatile uint8_t *p = (const volatile uint8_t *)ctx;
    return p && !p[6] && !p[0x71] && !p[0x12e] && !p[0x2ce] &&
           !(p[0x9c] && u32(ctx, 0xa0) == 3u) && !u32(ctx, 0x2578);
}

/* The capture builder owns its context until it hands it off. Two live
 * builders cannot initialize the same stock context at the same time.
 * A new use retires its previous token even when the plugin is now off. */
void pt_sdr_forget(uintptr_t context)
{
    if (!context || !atomic_load_explicit(&live, memory_order_acquire)) return;
    for (unsigned i = 0; i < PT_FRAME_SLOTS; ++i) {
        Exposure *f = &frames[(position(context) + i) & (PT_FRAME_SLOTS - 1u)];
        uint64_t old = atomic_load_explicit(&f->token, memory_order_acquire);
        if (old && old != RESERVED && f->context == context) {
            pt_sdr_retire(old);
            pt_sc_forget(old);
        }
    }
}

int pt_sdr_track(uintptr_t context, uint32_t sequence, uint32_t combo)
{
    return pt_sdr_track_quality(context, sequence, combo, 0u);
}

int pt_sdr_is_ultra(uint64_t token)
{
    if (!token || token == RESERVED) return 0;
    Exposure *f = lookup(token);
    return f->token == token && f->ultra == 1u && f->token == token;
}

int pt_sdr_track_quality(uintptr_t context, uint32_t sequence, uint32_t combo, unsigned ultra)
{
    if (ultra > 1u) return 0;
    if (!context || (context & 7u) || (combo != 0u && combo != 3u) || sequence == UINT32_MAX)
        return 0;
    for (unsigned n = 0; n < PT_FRAME_SLOTS; ++n) {
        unsigned i = (position(context) + n) & (PT_FRAME_SLOTS - 1u);
        Exposure *f = &frames[i];
        uint64_t empty = 0u;
        if (!atomic_compare_exchange_strong(&f->token, &empty, RESERVED)) continue;
        uint64_t id = atomic_fetch_add(&serial, 1u) + 1u;
        uint64_t token = (id << PT_FRAME_BITS) | i;
        if (token == RESERVED || !token) {
            f->token = 0u;
            return 0;
        }
        f->context = context;
        f->sequence = sequence;
        f->combo = combo;
        f->ultra = ultra;
        f->prepared_job = 0u;
        f->color = 0u;
        f->issued = 0u;
        f->writer = ~token;
        atomic_fetch_add(&live, 1u);
        atomic_store_explicit(&f->token, token, memory_order_release);
        return 1;
    }
    return 0; /* Never evict an older exposure which may still be encoding. */
}

static uint64_t current(uintptr_t ctx)
{
    if (!ctx || !atomic_load_explicit(&live, memory_order_acquire)) return 0u;
    for (unsigned i = 0; i < PT_FRAME_SLOTS; ++i) {
        Exposure *f = &frames[(position(ctx) + i) & (PT_FRAME_SLOTS - 1u)];
        uint64_t t = atomic_load_explicit(&f->token, memory_order_acquire);
        if (!t || t == RESERVED || f->context != ctx) continue;
        if (f->token == t && u32(ctx, 0x2fc) == 1u && u32(ctx, 0x294) == f->combo &&
            f->token == t) return t;
    }
    return 0u;
}

/* JOB is copied between the constructor and the ISP. Bind the copy supplied
 * by this WORK. Snapshot-only exposures acquire the sequence here. */
void pt_sdr_prepare(uintptr_t work)
{
    if (!work) return;
    uintptr_t job = pointer(work, 0x18);
    if (!job) return;
    uintptr_t ctx = pointer(job, 0x710);
    uint64_t t = current(ctx);
    if (!t) return;
    Exposure *f = lookup(t);
    uint32_t seq = u32(job, 0);
    /* A retry can contain another copy of the same job. Invalidate the old
     * pair of loads before testing the new path, even if it is rejected.
     * A different sequence cannot revoke a live exposure. */
    uint32_t bound = f->sequence;
    if (f->token != t || (bound && bound != seq)) return;
    f->prepared_job = 0u;
    f->color = 0u;
    f->issued = 0u;
    if (!seq || seq == UINT32_MAX || *(const volatile uint8_t *)(ctx + 0x2ce) ||
        *(const volatile uint8_t *)(job + 0x397) ||
        *(const volatile uint8_t *)(work + 0x68d4) || u32(ctx, 0x2578)) return;
    uint32_t empty = 0u;
    if (!atomic_compare_exchange_strong(&f->sequence, &empty, seq) && empty != seq) return;
    if (f->token == t) f->prepared_job = job;
}

/* A writer admitted after both ISP selections may finish its own previews
 * and file metadata. Its claim cannot authorize another main encode. */
int pt_sdr_claim_writer(uint64_t token)
{
    if (!token || token == RESERVED) return 0;
    Exposure *f = lookup(token);
    uint64_t idle = ~token;
    return f->token == token && f->issued == token &&
           atomic_compare_exchange_strong(&f->writer, &idle, token) &&
           f->token == token;
}

int pt_sdr_token_valid(uint64_t token)
{
    if (!token || token == RESERVED) return 0;
    Exposure *f = lookup(token);
    return (f->issued == token || f->writer == token) && f->token == token;
}

void pt_sdr_retire(uint64_t token)
{
    if (token && token != RESERVED &&
        atomic_compare_exchange_strong(&lookup(token)->token, &token, 0u))
        atomic_fetch_sub(&live, 1u);
}

/* A requested conversion can still be missing its two ISP loads. The
 * writer must distinguish that state from an ordinary native HLG job. */
uint64_t pt_sdr_request(uintptr_t job)
{
    if (!job) return 0u;
    uint64_t t = current(pointer(job, 0x710));
    if (!t || lookup(t)->sequence != u32(job, 0)) return 0u;
    return lookup(t)->token == t ? t : 0u;
}

uint64_t pt_sdr_job_token(uintptr_t job)
{
    uint64_t t = pt_sdr_request(job);
    return t && lookup(t)->issued == t && lookup(t)->token == t ? t : 0u;
}

/* The two ISP loads are in the same straight-line stock path. A color-space
 * selection by itself does not authorize a codec request. Compare the job
 * register against the already bound live copy before inspecting it. */
static int select_isp(uint64_t t, uintptr_t job, uint32_t field)
{
    Exposure *f = lookup(t);
    if (!job || f->prepared_job != job || f->token != t || f->sequence != u32(job, 0) ||
        f->context != pointer(job, 0x710)) return 0;
    if (field == PT_SDR_ISP_COLOR) f->color = t;
    else if (f->color == t) f->issued = t;
    else return 0;
    return f->token == t;
}

int pt_sdr_project(uintptr_t context, uintptr_t owner, uint32_t field)
{
    uint64_t t = current(context);
    if (!t) return 0;
    if (field == PT_SDR_ISP_COLOR || field == PT_SDR_ISP_TONE)
        return select_isp(t, owner, field);
    /* The initial display cache is populated at stage zero, before
     * the ISP runs. This grants no codec, EXIF or file permission. */
    if (field == PT_SDR_CACHE_COLOR || field == PT_SDR_CACHE_TONE)
        return lookup(t)->sequence != 0u && lookup(t)->token == t;
    if (!pt_sdr_token_valid(t)) return 0;
    if (field == PT_SDR_TONE) return 1;
    /* The in-memory playback builder passes the resolved container in
     * w21 (HIF 3, NEF 1). It has no file writer pointer. */
    if (field == PT_SDR_EMBEDDED)
        return owner == 3u ? 3 : (owner == 1u && !lookup(t)->combo);
    if (!owner || pointer(owner, 8) != context) return 0;
    /* Match the stock DCF type selector. The other bits identify the
     * storage slot, directory and file number, even on the first shot. */
    uint32_t kind = u32(owner, 0) & 0xfu;
    /* Bit zero projects the tone. Bit one additionally selects sRGB for
     * the rendered HIF. Leave the paired NEF's profile preference intact. */
    if (field == PT_SDR_FILE_TONE) return kind == 1u ? 3 : (kind == 2u && !lookup(t)->combo);
    return field == PT_SDR_FILE_COLOR && kind == 1u;
}
