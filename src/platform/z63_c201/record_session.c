/* C2.01 H.265 3:2 recording session and id 0x50 buffer ownership.
 *
 * The 12-10 reservation is the stock call 0x41046A6C(cfg, count) from
 * 0x40E705BC. Stock reserves five slots of 0x9F3400. This session replaces
 * that reservation with four slots of 0xBB5600 while the stock record path
 * uses the session geometry, then releases it and restores the stock
 * reservation on stop. All address values are stock C2.01 facts.
 */
#include "record_session.h"
#include "port.h"
#include "fenestra_memory.h"

/* Present only in the ProRes-enabled Port build. */
extern void fx_z63_prores_stop_drained(FxZ63PortState *, uint32_t) __attribute__((weak));

#ifdef FX_Z63_RECORD_HOST
extern uintptr_t fx_z63_record_host_slot_word, fx_z63_record_host_base_word;
extern uintptr_t fx_z63_record_host_flag, fx_z63_record_host_mode;
extern uintptr_t fx_z63_record_host_handle, fx_z63_record_host_pool50;
extern uintptr_t fx_z63_record_host_nctg, fx_z63_record_host_file_type;
extern uintptr_t fx_z63_record_host_size, fx_z63_record_host_rate;
extern uintptr_t fx_z63_record_host_size10, fx_z63_record_host_rate10;
extern uintptr_t fx_z63_record_host_movie;
#define REC_SLOT_WORD fx_z63_record_host_slot_word
#define REC_BASE_WORD fx_z63_record_host_base_word
#define REC_FLAG fx_z63_record_host_flag
#define REC_MODE fx_z63_record_host_mode
#define REC_HANDLE fx_z63_record_host_handle
#define REC_POOL50 fx_z63_record_host_pool50
#define REC_NCTG_WORD fx_z63_record_host_nctg
#define REC_FILE_TYPE fx_z63_record_host_file_type
#define REC_SIZE fx_z63_record_host_size
#define REC_RATE fx_z63_record_host_rate
#define REC_SIZE10 fx_z63_record_host_size10
#define REC_RATE10 fx_z63_record_host_rate10
#define REC_MOVIE_STATE fx_z63_record_host_movie
#else
#define REC_SLOT_WORD UINT64_C(0xa02b5fc80)
#define REC_BASE_WORD UINT64_C(0xa04150358)
#define REC_FLAG UINT64_C(0xa041505fb)
#define REC_MODE UINT64_C(0xa041504c8)
#define REC_HANDLE UINT64_C(0xa04150650)
#define REC_POOL50 UINT64_C(0xa032dda70)
#define REC_NCTG_WORD UINT64_C(0xa029936f0)
#define REC_FILE_TYPE UINT64_C(0xa03f0eee0)
#define REC_SIZE UINT64_C(0xa03f0efc4)
#define REC_RATE UINT64_C(0xa03f0efc8)
#define REC_SIZE10 UINT64_C(0xa03f0efcc)
#define REC_RATE10 UINT64_C(0xa03f0efd0)
#define REC_MOVIE_STATE UINT64_C(0xa03d857e0)
#define REC_TABLE2 UINT64_C(0xa041500c0)
#define REC_REC50 UINT64_C(0xa02b5fc78)
#endif

#define REC_STOCK_SLOT UINT32_C(0x009f3400)
#define REC_OPEN_SLOT UINT32_C(0x00bb5600)
#define REC_STOCK_COUNT 5u
#define REC_OPEN_COUNT 4u
#define REC_H265_FILE_TYPE 2u
#define REC_H26510_FILE_TYPE 3u
#define REC_UHD_SIZE 2u
#define REC_RATE_FIRST 6u
#define REC_RATE_LAST 8u

extern uint64_t fx_z63_record_stock_reserve(uint64_t, uint64_t, uint64_t, uint64_t,
                                            uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_record_stock_pair(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_record_stock_writer(uint64_t, uint64_t, uint64_t, uint64_t,
                                           uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_record_stock_stop(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_record_stock_ead0(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_record_stock_eb14(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_record_stock_rate(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_record_stock_nctg(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_record_stock_release(void);
uint64_t fx_z63_record_nctg(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);

static uint8_t rec_ld8(uintptr_t address) {
    return *(const volatile uint8_t *)address;
}

static uint32_t rec_ld32(uintptr_t address) {
    return *(const volatile uint32_t *)address;
}

static uint16_t rec_ld16(uintptr_t address) {
    return *(const volatile uint16_t *)address;
}

static void rec_st32(uintptr_t address, uint32_t value) {
    *(volatile uint32_t *)address = value;
}

static void rec_st16(uintptr_t address, uint16_t value) {
    *(volatile uint16_t *)address = value;
}

static uint64_t rec_ld64(uintptr_t address) {
    return *(const volatile uint64_t *)address;
}

static uint64_t rec_call8(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
}

static uint32_t rec_cfg_lo(uintptr_t cfg) {
    return (uint32_t)((uint64_t)cfg & UINT64_C(0xffffffff));
}

static uint32_t rec_cfg_hi(uintptr_t cfg) {
    return (uint32_t)(((uint64_t)cfg >> 32) & UINT64_C(0xffffffff));
}

static uintptr_t rec_cfg(uint32_t lo, uint32_t hi) {
    return (uintptr_t)(((uint64_t)hi << 32) | (uint64_t)lo);
}

static int rec_node_ok(uint32_t handle, uint32_t slot, uint32_t count) {
    uint32_t index = handle & UINT32_C(0xffff);
    if (((handle >> 16) & UINT32_C(0xff)) != UINT32_C(0x50) || index >= 10u) return 0;
    uintptr_t node = (uintptr_t)rec_ld64((uintptr_t)(REC_POOL50 + 8u + 8u * (uint64_t)index));
    if (!node) return 0;
    /* The stock pool accounts a 0x20000 header only on the observed
     * five-slot stock request. The open four-slot reservation is exact;
     * allowing the header on any other shape would make a malformed node
     * indistinguishable from the evidence-backed stock form. */
    uint32_t bytes = rec_ld32(node + UINT32_C(0x10));
    uint32_t exact = slot * count;
    int header_ok = bytes == exact;
    if (!header_ok && slot == REC_STOCK_SLOT && count == REC_STOCK_COUNT)
        header_ok = bytes == exact + UINT32_C(0x20000);
    return rec_ld32(node) == handle &&
           rec_ld64(node + 8u) == rec_ld64((uintptr_t)REC_BASE_WORD) &&
           header_ok &&
           rec_ld32(node + UINT32_C(0x18)) == slot &&
           rec_ld32(node + UINT32_C(0x1c)) == count;
}

static uint32_t rec_choice_bits(void) {
    uint32_t type = rec_ld32((uintptr_t)REC_FILE_TYPE);
    uintptr_t size_slot = type == REC_H26510_FILE_TYPE ? REC_SIZE10 : REC_SIZE;
    uintptr_t rate_slot = type == REC_H26510_FILE_TYPE ? REC_RATE10 : REC_RATE;
    uint32_t rate = rec_ld32(rate_slot);
    if ((type != REC_H265_FILE_TYPE && type != REC_H26510_FILE_TYPE) ||
        rec_ld32(size_slot) != REC_UHD_SIZE ||
        rate < REC_RATE_FIRST || rate > REC_RATE_LAST ||
        rec_ld32((uintptr_t)REC_MODE) != 2u)
        return 0u;
    return type;
}

static int rec_choice_ok(void) {
    return rec_choice_bits() != 0u;
}

static int rec_explicit_h265(FxZ63PortState *port, uint32_t *type, uint32_t *rate) {
    uint32_t t = rec_choice_bits();
    if (!port || !t) return 0;
    uint32_t kind = 0u, chosen_rate = 0u;
    if (!fx_z63_item51_opengate(port, t, &kind, &chosen_rate) ||
        kind != FX_Z63_H265_OPENGATE)
        return 0;
    uintptr_t rate_slot = t == REC_H26510_FILE_TYPE ? REC_RATE10 : REC_RATE;
    if (rec_ld32(rate_slot) != chosen_rate ||
        chosen_rate < REC_RATE_FIRST || chosen_rate > REC_RATE_LAST)
        return 0;
    if (type) *type = t;
    if (rate) *rate = chosen_rate;
    return 1;
}

static int rec_ready(void) {
#ifdef FX_Z63_RECORD_HOST
    return 1;
#else
    extern int fx_card_port_attachment_ready(void);
    extern int fx_card_port_boot_aborted(void);
    return fx_card_port_attachment_ready() && !fx_card_port_boot_aborted();
#endif
}

static int rec_auto_eligible(uintptr_t cfg, uint32_t count) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !cfg || count != REC_STOCK_COUNT ||
        atomic_load_explicit(&port->record.phase, memory_order_acquire) != FX_Z63_RECORD_IDLE ||
        atomic_load_explicit(&port->record.auto_active, memory_order_acquire) ||
        atomic_load_explicit(&port->record.h265_open, memory_order_acquire) ||
        !rec_explicit_h265(port, 0, 0))
        return 0;
    if (rec_ld32((uintptr_t)REC_MODE) != 2u ||
        rec_ld32((uintptr_t)REC_SLOT_WORD) != REC_STOCK_SLOT ||
        rec_ld8((uintptr_t)REC_FLAG) != 0u)
        return 0;
    if (rec_ld32(cfg + UINT32_C(0x3a4)) == 5u) return 0;
#ifndef FX_Z63_RECORD_HOST
    uintptr_t table = (uintptr_t)rec_ld64((uintptr_t)REC_TABLE2);
    if (!table || (uintptr_t)rec_ld64(table + UINT32_C(0x280)) != (uintptr_t)REC_REC50) return 0;
#endif
    return 1;
}

FxZ63RecordSession *fx_z63_record_session_state(void) {
    FxZ63PortState *port = fx_z63_port_state();
    return port ? &port->record : 0;
}

static int rec_bound(const FxZ63RecordSession *s) {
    return s && atomic_load_explicit(&s->bound, memory_order_acquire) && s->lease;
}

static int rec_owner_ok(const FxZ63RecordSession *s, const FxPlatformOwner *owner, uint64_t token) {
    return owner && token && rec_bound(s) && s->lease == token &&
           s->owner == owner->owner && s->generation == owner->generation;
}

static void rec_bind(FxZ63RecordSession *s, const FxPlatformOwner *owner, uint64_t token) {
    s->owner = owner->owner;
    s->generation = owner->generation;
    s->lease = token;
    atomic_store_explicit(&s->bound, 1u, memory_order_release);
}

static void rec_unbind(FxZ63RecordSession *s) {
    atomic_store_explicit(&s->bound, 0u, memory_order_release);
    s->owner = 0u;
    s->generation = 0u;
    s->lease = 0u;
}

void fx_z63_record_session_init(FxZ63RecordSession *s) {
    if (!s) return;
    s->stock_slot = REC_STOCK_SLOT;
    s->open_slot = REC_OPEN_SLOT;
    s->stock_count = REC_STOCK_COUNT;
    s->open_count = REC_OPEN_COUNT;
}

int fx_z63_record_active(void) {
    FxZ63RecordSession *s = fx_z63_record_session_state();
    if (!s || atomic_load_explicit(&s->phase, memory_order_acquire) != FX_Z63_RECORD_ACTIVE)
        return 0;
    uint32_t token = atomic_load_explicit(&s->token, memory_order_acquire);
    return token && rec_ld32((uintptr_t)REC_HANDLE) == token &&
           rec_ld8((uintptr_t)REC_FLAG) == 1u &&
           rec_ld32((uintptr_t)REC_MODE) == 2u;
}

int fx_z63_record_h265_active(void) {
    FxZ63RecordSession *s = fx_z63_record_session_state();
    if (!s || s->kind != FX_Z63_RECORD_KIND_H265 ||
        !atomic_load_explicit(&s->h265_open, memory_order_acquire))
        return 0;
    uint32_t flag = rec_ld8((uintptr_t)REC_FLAG);
    uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
    if (atomic_load_explicit(&s->auto_active, memory_order_acquire))
        return flag == 1u && handle != 0u &&
               handle == atomic_load_explicit(&s->handle, memory_order_acquire) &&
               rec_ld32((uintptr_t)REC_MODE) == 2u;
    return fx_z63_record_active();
}

static FxResult rec_reserve(uintptr_t cfg, uint32_t slot, uint32_t count, int latch) {
    FxZ63RecordSession *s = fx_z63_record_session_state();
    if (!s) return FX_STATE;
    rec_st32((uintptr_t)REC_SLOT_WORD, slot);
    uint64_t result = rec_call8((uint64_t)cfg, count, 0u, 0u, 0u, 0u, 0u, 0u);
    rec_st32((uintptr_t)REC_SLOT_WORD, (uint32_t)s->stock_slot);
    if ((result & UINT64_C(1)) == 0u) return FX_IO;
    uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
    if (rec_ld8((uintptr_t)REC_FLAG) != 1u || !rec_node_ok(handle, slot, count)) {
        (void)fx_z63_record_stock_release();
        return FX_INTEGRITY;
    }
    atomic_store_explicit(&s->handle, handle, memory_order_release);
    if (latch) {
        atomic_store_explicit(&s->token, handle, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_H265;
        atomic_store_explicit(&s->h265_open, 1u, memory_order_release);
        fx_z63_movie_record_started(fx_z63_port_state());
    }
    return FX_OK;
}

/* The G2 N-RAW tier row rejects every non-IDLE phase, so a BEGIN that starts
 * after that check must not latch ACTIVE under an in-flight stock write.
 * BEGIN/STOP/DETACH therefore share the video service lock. */
static int rec_lock_take(FxZ63PortState *port) {
    uint32_t spins = 0u;
    while (atomic_exchange_explicit(&port->video_lock, 1u, memory_order_acquire)) {
        if (++spins >= 200000u) return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 1;
}

static void rec_lock_give(FxZ63PortState *port) {
    atomic_store_explicit(&port->video_lock, 0u, memory_order_release);
}

static int rec_video_take(FxZ63PortState *port) {
    return rec_lock_take(port);
}

static void rec_video_give(FxZ63PortState *port) {
    if (atomic_load_explicit(&port->record.phase, memory_order_acquire) == FX_Z63_RECORD_IDLE)
        fx_z63_movie_record_stopped(port);
    rec_lock_give(port);
}

static FxResult rec_begin_locked(FxPlatformOwner *owner, uint64_t token) {
    FxZ63RecordSession *s = fx_z63_record_session_state();
    if (!s) return FX_STATE;
    if (!owner || !token || !(owner->capabilities & FX_SDK_BINDING)) return FX_ARGUMENT;
    if (!rec_ready()) return FX_INTERRUPTED;
    if (atomic_load_explicit(&s->auto_active, memory_order_acquire)) return FX_BUSY;
    uint32_t phase = atomic_load_explicit(&s->phase, memory_order_acquire);
    if (rec_bound(s) && !rec_owner_ok(s, owner, token)) return FX_STALE;
    if (phase == FX_Z63_RECORD_ACTIVE || phase == FX_Z63_RECORD_ARMED) return FX_BUSY;
    if (rec_ld32((uintptr_t)REC_MOVIE_STATE) != 0u) return FX_BUSY;
    if (!rec_choice_ok()) return FX_CAPABILITY;
    uint32_t flag = rec_ld8((uintptr_t)REC_FLAG);
    uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
    if (!flag) {
        rec_bind(s, owner, token);
        atomic_store_explicit(&s->requested, 1u, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_ARMED, memory_order_release);
        atomic_store_explicit(&s->result, (uint32_t)FX_OK, memory_order_release);
        return FX_OK;
    }
    if (!handle) return FX_INTEGRITY;
    uintptr_t cfg = rec_cfg(s->cfg_lo, s->cfg_hi);
    if (!cfg) return FX_STATE;
    if (!rec_node_ok(handle, REC_STOCK_SLOT, REC_STOCK_COUNT)) return FX_STATE;
    if (!rec_explicit_h265(fx_z63_port_state(), 0, 0)) {
        rec_bind(s, owner, token);
        atomic_store_explicit(&s->token, handle, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_H265;
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        atomic_store_explicit(&s->result, (uint32_t)FX_OK, memory_order_release);
        return FX_OK;
    }
    rec_bind(s, owner, token);
    (void)fx_z63_record_stock_release();
    if (rec_ld8((uintptr_t)REC_FLAG) != 0u || rec_ld32((uintptr_t)REC_HANDLE) != 0u) {
        rec_unbind(s);
        return FX_IO;
    }
    FxResult result = rec_reserve(cfg, REC_OPEN_SLOT, REC_OPEN_COUNT, 1);
    if (result != FX_OK) {
        (void)rec_reserve(cfg, REC_STOCK_SLOT, REC_STOCK_COUNT, 0);
        atomic_store_explicit(&s->result, (uint32_t)result, memory_order_release);
        rec_unbind(s);
        return result;
    }
    atomic_store_explicit(&s->requested, 0u, memory_order_release);
    atomic_store_explicit(&s->result, (uint32_t)FX_OK, memory_order_release);
    return FX_OK;
}

FxResult fx_z63_record_session_begin(FxPlatformOwner *owner, uint64_t token) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return FX_STATE;
    if (!rec_video_take(port)) return FX_BUSY;
    FxResult result = rec_begin_locked(owner, token);
    rec_video_give(port);
    return result;
}

static FxResult rec_stop_locked(FxPlatformOwner *owner, uint64_t token) {
    FxZ63RecordSession *s = fx_z63_record_session_state();
    if (!s) return FX_STATE;
    if (!rec_bound(s)) return FX_OK;
    if (!rec_owner_ok(s, owner, token)) return FX_STALE;
    uint32_t phase = atomic_load_explicit(&s->phase, memory_order_acquire);
    if (phase != FX_Z63_RECORD_ACTIVE) {
        atomic_store_explicit(&s->requested, 0u, memory_order_release);
        if (phase == FX_Z63_RECORD_ARMED) {
            atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
            s->kind = FX_Z63_RECORD_KIND_NONE;
            atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        }
        rec_unbind(s);
        return FX_OK;
    }
    if (rec_ld32((uintptr_t)REC_MOVIE_STATE) != 0u) return FX_BUSY;
    if (!fx_z63_record_active()) {
        atomic_store_explicit(&s->token, 0u, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        rec_unbind(s);
        return FX_OK;
    }
    int open = atomic_load_explicit(&s->h265_open, memory_order_acquire) != 0u;
    uint32_t slot = open ? REC_OPEN_SLOT : REC_STOCK_SLOT;
    uint32_t count = open ? REC_OPEN_COUNT : REC_STOCK_COUNT;
    if (!rec_node_ok(rec_ld32((uintptr_t)REC_HANDLE), slot, count))
        return FX_INTEGRITY;
    atomic_store_explicit(&s->phase, FX_Z63_RECORD_STOPPING, memory_order_release);
    (void)fx_z63_record_stock_release();
    if (rec_ld8((uintptr_t)REC_FLAG) != 0u || rec_ld32((uintptr_t)REC_HANDLE) != 0u) {
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_FAULT, memory_order_release);
        return FX_IO;
    }
    atomic_store_explicit(&s->token, 0u, memory_order_release);
    atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
    s->kind = FX_Z63_RECORD_KIND_NONE;
    atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
    atomic_store_explicit(&s->result, (uint32_t)FX_OK, memory_order_release);
    rec_unbind(s);
    return FX_OK;
}

FxResult fx_z63_record_session_stop(FxPlatformOwner *owner, uint64_t token) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return FX_STATE;
    if (!rec_video_take(port)) return FX_BUSY;
    FxResult result = rec_stop_locked(owner, token);
    rec_video_give(port);
    return result;
}

uint64_t fx_z63_record_release(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_record_stock_release();
    FxZ63PortState *port = fx_z63_port_state();
    /* The stock stop/release has drained; finish a deferred ProRes lease
     * restore without waiting for another module request. That restore takes
     * video_lock itself, so it must run before this route takes the lock for
     * its own session bookkeeping - otherwise a deferred/retire restore would
     * spin against our hold and be lost. */
    if (fx_z63_prores_stop_drained)
        fx_z63_prores_stop_drained(port, rec_ld32((uintptr_t)REC_MOVIE_STATE));
    if (!port) return result;
    /* Fail closed: if a service call owns the lock, leave the session in its
     * non-idle phase so the G2 tier stays read-only and retry on the next
     * release/stop instead of publishing a half-updated session. */
    if (!rec_video_take(port)) return result;
    FxZ63RecordSession *s = &port->record;
    if (atomic_load_explicit(&s->phase, memory_order_acquire) == FX_Z63_RECORD_ACTIVE &&
        rec_ld8((uintptr_t)REC_FLAG) == 0u && rec_ld32((uintptr_t)REC_HANDLE) == 0u) {
        atomic_store_explicit(&s->token, 0u, memory_order_release);
        atomic_store_explicit(&s->handle, 0u, memory_order_release);
        atomic_store_explicit(&s->requested, 0u, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        atomic_store_explicit(&s->result, FX_OK, memory_order_release);
        rec_unbind(s);
    }
    if (atomic_load_explicit(&s->auto_active, memory_order_acquire) &&
        rec_ld8((uintptr_t)REC_FLAG) == 0u && rec_ld32((uintptr_t)REC_HANDLE) == 0u) {
        atomic_store_explicit(&s->auto_active, 0u, memory_order_release);
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        atomic_store_explicit(&s->handle, 0u, memory_order_release);
        if (s->kind == FX_Z63_RECORD_KIND_H265) s->kind = FX_Z63_RECORD_KIND_NONE;
    }
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    rec_video_give(port);
    return result;
}

FxResult fx_z63_record_session_status(Z63RecordStatus *status) {
    if (!status) return FX_ARGUMENT;
    FxZ63RecordSession *s = fx_z63_record_session_state();
    if (!s) return FX_STATE;
    status->phase = atomic_load_explicit(&s->phase, memory_order_acquire);
    status->token = atomic_load_explicit(&s->token, memory_order_acquire);
    status->handle = rec_ld32((uintptr_t)REC_HANDLE);
    status->slot = status->phase == FX_Z63_RECORD_ACTIVE ? s->open_slot :
                   rec_ld32((uintptr_t)REC_SLOT_WORD);
    status->count = status->phase == FX_Z63_RECORD_ACTIVE ? s->open_count :
                    status->slot == REC_STOCK_SLOT ? REC_STOCK_COUNT : 0u;
    status->cfg_lo = s->cfg_lo;
    status->cfg_hi = s->cfg_hi;
    status->result = atomic_load_explicit(&s->result, memory_order_acquire);
    return FX_OK;
}

static FxResult rec_owner_close(FxPlatformOwner *owner, uint64_t token) {
    FxZ63RecordSession *s = fx_z63_record_session_state();
    if (!s) return FX_STATE;
    if (!rec_bound(s)) return FX_OK;
    if (!rec_owner_ok(s, owner, token)) return FX_STALE;
    uint32_t phase = atomic_load_explicit(&s->phase, memory_order_acquire);
    if (phase == FX_Z63_RECORD_ACTIVE && rec_ld32((uintptr_t)REC_MOVIE_STATE) != 0u) {
        /* The original recording stop owns the release order. Keep the
         * geometry latch until the stock release hook observes the drain. */
        rec_unbind(s);
        return FX_OK;
    }
    if (phase == FX_Z63_RECORD_ARMED) {
        atomic_store_explicit(&s->requested, 0u, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        rec_unbind(s);
        return FX_OK;
    }
    if (phase != FX_Z63_RECORD_ACTIVE && phase != FX_Z63_RECORD_STOPPING) {
        rec_unbind(s);
        return FX_OK;
    }
    if (!fx_z63_record_active()) {
        atomic_store_explicit(&s->token, 0u, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        rec_unbind(s);
        return FX_OK;
    }
    int open = atomic_load_explicit(&s->h265_open, memory_order_acquire) != 0u;
    if (!rec_node_ok(rec_ld32((uintptr_t)REC_HANDLE), open ? REC_OPEN_SLOT : REC_STOCK_SLOT,
                     open ? REC_OPEN_COUNT : REC_STOCK_COUNT))
        return FX_INTEGRITY;
    atomic_store_explicit(&s->phase, FX_Z63_RECORD_STOPPING, memory_order_release);
    (void)fx_z63_record_stock_release();
    if (rec_ld8((uintptr_t)REC_FLAG) != 0u || rec_ld32((uintptr_t)REC_HANDLE) != 0u) {
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
        return FX_BUSY;
    }
    atomic_store_explicit(&s->token, 0u, memory_order_release);
    atomic_store_explicit(&s->handle, 0u, memory_order_release);
    atomic_store_explicit(&s->requested, 0u, memory_order_release);
    atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
    s->kind = FX_Z63_RECORD_KIND_NONE;
    atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
    atomic_store_explicit(&s->result, (uint32_t)FX_OK, memory_order_release);
    rec_unbind(s);
    return FX_OK;
}

FxResult fx_z63_record_resource(uint32_t resource_op, FxPlatformOwner *owner, uint64_t token,
                                uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a) {
    if (!owner || !cookie) return FX_ARGUMENT;
    if (resource_op == FX_RESOURCE_ATTACH) {
        if (!token || !(owner->capabilities & FX_SDK_BINDING)) return FX_CAPABILITY;
        *cookie = token;
        return FX_OK;
    }
    if (resource_op == FX_RESOURCE_DETACH) {
        if (*cookie != token) return FX_STALE;
        FxZ63PortState *port = fx_z63_port_state();
        if (!port) return FX_STATE;
        if (!rec_video_take(port)) return FX_BUSY;
        FxResult result = rec_owner_close(owner, token);
        rec_video_give(port);
        if (result == FX_OK) *cookie = 0u;
        return result;
    }
    if (resource_op == FX_RESOURCE_PANIC) {
        if (*cookie != token) return FX_STALE;
        FxZ63PortState *port = fx_z63_port_state();
        if (!port) return FX_STATE;
        if (!rec_video_take(port)) return FX_BUSY;
        FxResult result = rec_owner_close(owner, token);
        rec_video_give(port);
        return result;
    }
    if (resource_op != FX_RESOURCE_CALL) return FX_ARGUMENT;
    if (*cookie != token) return FX_STALE;
    if (!q || !a || q->arg[3]) return FX_ARGUMENT;
    if (q->arg[2] > UINT64_C(0xffffffff)) return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    FxResult result;
    if (op == Z63_RECORD_BEGIN) {
        if (q->bytes) return FX_ARGUMENT;
        result = fx_z63_record_session_begin(owner, token);
        if (result != FX_OK) return result;
    } else if (op == Z63_RECORD_STOP) {
        if (q->bytes) return FX_ARGUMENT;
        result = fx_z63_record_session_stop(owner, token);
        if (result != FX_OK) return result;
    } else if (op != Z63_RECORD_STATUS || q->bytes) {
        return FX_ARGUMENT;
    }
    Z63RecordStatus status;
    result = fx_z63_record_session_status(&status);
    if (result == FX_OK) {
        memcpy(a->data, &status, sizeof(status));
        a->bytes = sizeof(status);
    }
    return result;
}

/* Every reservation enters here under video_lock: the stock call reads the
 * shared slot word, so the temporary 0xBB5600 swap is serialized with all
 * other reservations and with session begin/stop. A lock timeout returns
 * failure without touching either the word or stock state. */
static uint64_t rec_resv_locked(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordSession *s = port ? &port->record : 0;
    if (!s) return fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
    if (atomic_load_explicit(&s->phase, memory_order_acquire) == FX_Z63_RECORD_ACTIVE ||
        atomic_load_explicit(&s->auto_active, memory_order_acquire) ||
        atomic_load_explicit(&s->h265_open, memory_order_acquire))
        return fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
    if (rec_auto_eligible((uintptr_t)a0, (uint32_t)a1)) {
        atomic_store_explicit(&s->auto_active, 0u, memory_order_release);
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        atomic_store_explicit(&s->handle, 0u, memory_order_release);
        if (s->kind == FX_Z63_RECORD_KIND_H265) s->kind = FX_Z63_RECORD_KIND_NONE;
        rec_st32((uintptr_t)REC_SLOT_WORD, REC_OPEN_SLOT);
        uint64_t result = rec_call8(a0, REC_OPEN_COUNT, a2, a3, a4, a5, a6, a7);
        rec_st32((uintptr_t)REC_SLOT_WORD, REC_STOCK_SLOT);
        uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
        if ((result & UINT64_C(1)) != 0u &&
            rec_ld8((uintptr_t)REC_FLAG) == 1u && handle &&
            rec_node_ok(handle, REC_OPEN_SLOT, REC_OPEN_COUNT)) {
            atomic_store_explicit(&s->handle, handle, memory_order_release);
            s->kind = FX_Z63_RECORD_KIND_H265;
            atomic_store_explicit(&s->h265_open, 1u, memory_order_release);
            atomic_store_explicit(&s->auto_active, 1u, memory_order_release);
            atomic_store_explicit(&s->result, (uint32_t)FX_OK, memory_order_release);
            fx_z63_movie_record_started(port);
            return result;
        }
        if (rec_ld8((uintptr_t)REC_FLAG) == 1u)
            (void)fx_z63_record_stock_release();
        atomic_store_explicit(&s->result, (uint32_t)FX_IO, memory_order_release);
        return fx_z63_record_stock_reserve(a0, REC_STOCK_COUNT, a2, a3, a4, a5, a6, a7);
    }
    if (a1 == REC_STOCK_COUNT && rec_ld32((uintptr_t)REC_MODE) == 2u &&
        rec_ld32((uintptr_t)REC_SLOT_WORD) == REC_STOCK_SLOT) {
        s->cfg_lo = rec_cfg_lo((uintptr_t)a0);
        s->cfg_hi = rec_cfg_hi((uintptr_t)a0);
    }
    if (atomic_load_explicit(&s->phase, memory_order_acquire) == FX_Z63_RECORD_ARMED &&
        a1 == REC_STOCK_COUNT && rec_choice_ok() &&
        rec_explicit_h265(port, 0, 0)) {
        rec_st32((uintptr_t)REC_SLOT_WORD, REC_OPEN_SLOT);
        uint64_t result = rec_call8(a0, REC_OPEN_COUNT, a2, a3, a4, a5, a6, a7);
        rec_st32((uintptr_t)REC_SLOT_WORD, REC_STOCK_SLOT);
        if ((result & UINT64_C(1)) != 0u) {
            uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
            if (rec_ld8((uintptr_t)REC_FLAG) == 1u && rec_node_ok(handle, REC_OPEN_SLOT, REC_OPEN_COUNT)) {
                atomic_store_explicit(&s->handle, handle, memory_order_release);
                atomic_store_explicit(&s->token, handle, memory_order_release);
                atomic_store_explicit(&s->phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
                s->kind = FX_Z63_RECORD_KIND_H265;
                atomic_store_explicit(&s->h265_open, 1u, memory_order_release);
                fx_z63_movie_record_started(port);
                return result;
            }
            if (rec_ld8((uintptr_t)REC_FLAG) == 1u) (void)fx_z63_record_stock_release();
        }
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        atomic_store_explicit(&s->result, (uint32_t)FX_IO, memory_order_release);
        return fx_z63_record_stock_reserve(a0, REC_STOCK_COUNT, a2, a3, a4, a5, a6, a7);
    }
    if (atomic_load_explicit(&s->phase, memory_order_acquire) == FX_Z63_RECORD_ARMED &&
        a1 == REC_STOCK_COUNT && rec_choice_ok()) {
        uint64_t result = fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
        uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
        if ((result & UINT64_C(1)) != 0u && rec_ld8((uintptr_t)REC_FLAG) == 1u &&
            rec_node_ok(handle, REC_STOCK_SLOT, REC_STOCK_COUNT)) {
            atomic_store_explicit(&s->handle, handle, memory_order_release);
            atomic_store_explicit(&s->token, handle, memory_order_release);
            atomic_store_explicit(&s->phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
            s->kind = FX_Z63_RECORD_KIND_H265;
            atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
            atomic_store_explicit(&s->result, (uint32_t)FX_OK, memory_order_release);
            fx_z63_movie_record_started(port);
            return result;
        }
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        atomic_store_explicit(&s->result, (uint32_t)FX_IO, memory_order_release);
        return result;
    }
    return fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_record_resv(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!rec_lock_take(port)) return 0u;
    uint64_t result = rec_resv_locked(a0, a1, a2, a3, a4, a5, a6, a7);
    rec_lock_give(port);
    return result;
}

static const uint16_t rec_pair_open[2] = {UINT16_C(0x0f00), UINT16_C(0x0a00)};

uint64_t fx_z63_record_pair(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (fx_z63_record_h265_active() && a0 == 2u)
        return (uint64_t)(uintptr_t)rec_pair_open;
    return fx_z63_record_stock_pair(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_record_reg(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (fx_z63_record_h265_active() && a1) {
        uintptr_t d = (uintptr_t)a1;
        if (rec_ld32(d + 0x20u) == UINT32_C(0x7e9000) &&
            rec_ld16(d + 0x24u) == UINT16_C(0xf00) &&
            rec_ld16(d + 0x30u) == UINT16_C(0x870)) {
            rec_st32(d + 0x20u, UINT32_C(0x960000));
            rec_st32(d + 0x28u, UINT32_C(0x500000));
            rec_st16(d + 0x30u, UINT16_C(0xa00));
        } else if (rec_ld32(d + 0x20u) == UINT32_C(0xa8c000) &&
                   rec_ld16(d + 0x24u) == UINT16_C(0x1400) &&
                   rec_ld16(d + 0x30u) == UINT16_C(0x870)) {
            rec_st32(d + 0x20u, UINT32_C(0xc80000));
            rec_st32(d + 0x28u, UINT32_C(0x640000));
            rec_st16(d + 0x30u, UINT16_C(0xa00));
        }
    }
    return fx_z63_record_stock_writer(a0, a1, a2, a3, a4, a5, a6, a7);
}

static uint32_t rec_bld_size(uint32_t value) {
    if (value == UINT32_C(0xa8c000) || value == UINT32_C(0xaa0000)) return UINT32_C(0xc80000);
    if (value == UINT32_C(0x7e9000) || value == UINT32_C(0x7f8000)) return UINT32_C(0x960000);
    return 0u;
}

uint64_t fx_z63_record_bld(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (fx_z63_record_h265_active() && a1) {
        uintptr_t d = (uintptr_t)a1;
        uint32_t rows = rec_ld32(d + 0x30u);
        uint32_t size = rec_ld32(d + 0x20u);
        uint32_t half = rec_bld_size(rec_ld32(d + 0x28u));
        if ((rows == UINT32_C(0x870) || rows == UINT32_C(0x880)) &&
            (size == UINT32_C(0x440000) || size == UINT32_C(0x550000)) && half) {
            rec_st32(d + 0x20u, size == UINT32_C(0x440000) ? UINT32_C(0x500000) : UINT32_C(0x640000));
            rec_st32(d + 0x28u, half);
            rec_st32(d + 0x30u, UINT32_C(0xa00));
        } else if (rows == UINT32_C(0x440) &&
                   (size == UINT32_C(0x440000) || size == UINT32_C(0x550000)) && half &&
                   rec_ld32(d + 0x58u) == UINT32_C(0x400440)) {
            rec_st32(d + 0x20u, size == UINT32_C(0x440000) ? UINT32_C(0x500000) : UINT32_C(0x640000));
            rec_st32(d + 0x28u, half);
            rec_st32(d + 0x30u, UINT32_C(0x500));
            rec_st32(d + 0x58u, UINT32_C(0x400500));
        }
    }
    return fx_z63_record_stock_writer(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_record_stop(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t surface) {
    if (fx_z63_record_h265_active() && a1 == 3u && surface &&
        rec_ld32((uintptr_t)surface + 4u) == (uint32_t)a0 &&
        rec_ld16((uintptr_t)surface + UINT32_C(0x12)) == UINT16_C(0xa00))
        a1 = 2u;
    return fx_z63_record_stock_stop(a0, a1, a2, a3, 0u, 0u, 0u, 0u);
}

static int rec_apart(uintptr_t in, uintptr_t out) {
    return in && out && (out + 4u <= in || out >= in + 0x28u);
}

static void rec_rows(uintptr_t out) {
    if (rec_ld16(out) == UINT16_C(6064) && rec_ld16(out + 2u) == UINT16_C(3432))
        rec_st16(out + 2u, UINT16_C(4040));
}

uint64_t fx_z63_record_ead0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint32_t sel = in ? rec_ld32(in + 8u) : 1u;
    uint32_t idx = in ? rec_ld32(in + 4u) : 0u;
    uint64_t result = fx_z63_record_stock_ead0(a0, a1, a2, a3, a4, a5, a6, a7);
    if (rec_apart(in, out) && (sel ? idx == 14u : idx == 3u) &&
        fx_z63_record_h265_active()) rec_rows(out);
    return result;
}

uint64_t fx_z63_record_eb14(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint32_t idx = in ? rec_ld32(in + 4u) : 0u;
    uint64_t result = fx_z63_record_stock_eb14(a0, a1, a2, a3, a4, a5, a6, a7);
    if (rec_apart(in, out) && idx == 3u && fx_z63_record_h265_active()) rec_rows(out);
    return result;
}

uint64_t fx_z63_record_rate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t key = (uintptr_t)a0, dst = (uintptr_t)a1;
    uint32_t k0 = key ? rec_ld32(key) : 9u;
    uint32_t k1 = key ? rec_ld32(key + 4u) : 9u;
    uint32_t k2 = key ? rec_ld32(key + 8u) : 9u;
    uint32_t k3 = key ? rec_ld32(key + 12u) : 0u;
    uint64_t result = fx_z63_record_stock_rate(a0, a1, a2, a3, a4, a5, a6, a7);
    if (k0 == 1u && k1 < 2u && k2 == 2u && k3 >= REC_RATE_FIRST && k3 <= REC_RATE_LAST &&
        dst && rec_ld32(dst + 8u) == UINT32_C(0x870) && fx_z63_record_h265_active())
        rec_st32(dst + 8u, UINT32_C(0xa00));
    return result;
}

uint64_t fx_z63_record_nctg(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t context = (uintptr_t)a0, record = (uintptr_t)a1;
    uint32_t mode = context ? rec_ld32(context + 0x0cu) : 0u;
    uint32_t proxy = context ? *(const volatile uint8_t *)(context + 0xecu) : 1u;
    uint64_t result = fx_z63_record_stock_nctg(a0, a1, a2, a3, a4, a5, a6, a7);
    if (record && proxy == 0u && mode == 2u && fx_z63_record_h265_active() &&
        rec_ld32(record + UINT32_C(0xc4)) == UINT32_C(0x08700f00))
        rec_st32(record + UINT32_C(0xc4), UINT32_C(0x0a000f00));
    return result;
}
