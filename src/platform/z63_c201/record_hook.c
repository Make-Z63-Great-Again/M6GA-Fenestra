/* C2.01 H.265 3:2 recording-session hook.
 *
 * The prores_ctrl WLM owns the complete record-session policy and publishes
 * it through camera.video.record_session/v2. This privileged side validates
 * the policy and mechanically applies it to the stock reservation, geometry,
 * writer and rate routes while keeping the shared FxZ63RecordSession fields
 * and lease bridge consumed by the rest of the Port.
 */
#include "record_session.h"
#include "port.h"
#include "item51.h"
#include "fenestra_memory.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_weak.h"

/* Present only in the ProRes-enabled Port build. */
FX_WEAK_DECL(void, fx_z63_prores_stop_drained, (FxZ63PortState *, uint32_t));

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

#define REC_CFG_STAGE_OFF UINT32_C(0x3a4)
#define REC_TABLE2_SPAN UINT32_C(0x280)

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

static uint32_t rec_cfg_lo(uintptr_t cfg) {
    return (uint32_t)((uint64_t)cfg & UINT64_C(0xffffffff));
}

static uint32_t rec_cfg_hi(uintptr_t cfg) {
    return (uint32_t)(((uint64_t)cfg >> 32) & UINT64_C(0xffffffff));
}

static uintptr_t rec_cfg(uint32_t lo, uint32_t hi) {
    return (uintptr_t)(((uint64_t)hi << 32) | (uint64_t)lo);
}

static int rec_policy_valid(const FxZ63RecordPolicySet *p) {
    if (!p || p->reserved[0] || p->reserved[1] || p->reserved[2] || p->reserved[3] ||
        !p->stock_slot || !p->open_slot || p->stock_slot == p->open_slot ||
        !p->stock_count || !p->open_count ||
        p->stock_count > 16u || p->open_count > 16u ||
        !p->stock_header || !p->handle_tag || p->handle_tag > 0xffu ||
        !p->handle_index_max || p->handle_index_max > 16u ||
        !p->file_type_h265 || !p->file_type_h26510 ||
        p->file_type_h265 > 15u || p->file_type_h26510 > 15u ||
        p->file_type_h265 == p->file_type_h26510 ||
        !p->uhd_size || !p->rate_first || p->rate_first > p->rate_last ||
        p->rate_last > 32u || !p->mode_explicit || !p->opengate_kind ||
        p->auto_enabled > 1u || !p->stage_reject ||
        p->kind_h265 == FX_Z63_RECORD_KIND_NONE ||
        p->kind_h265 > FX_Z63_RECORD_KIND_NRAW ||
        !p->pair_key || !p->pair_open[0] || !p->pair_open[1] ||
        p->pair_open[0] > 0xffffu || p->pair_open[1] > 0xffffu ||
        !p->bld_rows_low[0] || !p->bld_rows_low[1] || !p->bld_rows_high ||
        !p->bld_rows_out || !p->bld_rows_out_low ||
        !p->bld_extra_in || !p->bld_extra_out ||
        !p->stop_open_arg || !p->stop_stock_arg || !p->stop_surface_rows ||
        !p->geom_width || p->geom_width > 0xffffu ||
        !p->geom_height_in || !p->geom_height_out ||
        p->geom_height_in > 0xffffu || p->geom_height_out > 0xffffu ||
        p->geom_height_in == p->geom_height_out ||
        !p->geom_sel_idx || !p->geom_default_idx ||
        !p->rate_k0 || !p->rate_k2 || !p->rate_in_rows || !p->rate_out_rows ||
        p->rate_in_rows == p->rate_out_rows ||
        !p->nctg_mode || p->nctg_proxy > 1u ||
        p->nctg_in == p->nctg_out)
        return 0;
    for (uint32_t i = 0u; i < FX_Z63_RECORD_REG_RULES; ++i) {
        if (!p->reg_in_size[i] || !p->reg_in_half[i] || !p->reg_in_rows[i] ||
            !p->reg_out_size[i] || !p->reg_out_half[i] || !p->reg_out_rows[i])
            return 0;
    }
    for (uint32_t i = 0u; i < FX_Z63_RECORD_SIZE_RULES; ++i)
        if (!p->bld_size_in[i] || !p->bld_size_out[i])
            return 0;
    for (uint32_t i = 0u; i < FX_Z63_RECORD_HALF_RULES; ++i)
        if (!p->bld_half_in[i] || !p->bld_half_out[i])
            return 0;
    return 1;
}

static uint32_t rec_revision(FxZ63PortState *port) {
    _Atomic uint32_t *slot = &port->record_hook.revision;
    uint32_t revision = atomic_load_explicit(slot, memory_order_acquire);
    if (!revision) {
        uint32_t expected = 0u;
        (void)atomic_compare_exchange_strong_explicit(
            slot, &expected, 1u, memory_order_acq_rel, memory_order_acquire);
        revision = atomic_load_explicit(slot, memory_order_acquire);
    }
    return revision;
}

static uint32_t rec_revision_bump(FxZ63PortState *port) {
    uint32_t revision = rec_revision(port);
    if (revision != UINT32_MAX)
        revision += 1u;
    atomic_store_explicit(&port->record_hook.revision, revision, memory_order_release);
    return revision;
}

static uint32_t rec_hook_begin(FxZ63PortState *port) {
    FxZ63RecordHook *hook = &port->record_hook;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_relaxed);
    if (sequence >= UINT32_MAX - 2u)
        sequence = 0u;
    atomic_store_explicit(&hook->sequence, sequence + 1u, memory_order_release);
    return sequence + 1u;
}

static void rec_hook_end(FxZ63PortState *port, uint32_t sequence, uint32_t valid) {
    atomic_store_explicit(&port->record_hook.valid, valid, memory_order_relaxed);
    atomic_store_explicit(&port->record_hook.sequence, sequence + 1u, memory_order_release);
}

static void rec_policy_publish(FxZ63PortState *port, const FxZ63RecordPolicySet *policy) {
    FxZ63RecordHook *hook = &port->record_hook;
    const uint8_t *src = (const uint8_t *)policy;
    const uint32_t count = (uint32_t)(sizeof(*policy) / sizeof(uint32_t));
    uint32_t sequence = rec_hook_begin(port);
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t word;
        memcpy(&word, src + i * sizeof(word), sizeof(word));
        atomic_store_explicit(&hook->words[i], word, memory_order_relaxed);
    }
    hook->pair_open[0] = (uint16_t)policy->pair_open[0];
    hook->pair_open[1] = (uint16_t)policy->pair_open[1];
    port->record.stock_slot = policy->stock_slot;
    port->record.open_slot = policy->open_slot;
    port->record.stock_count = policy->stock_count;
    port->record.open_count = policy->open_count;
    rec_hook_end(port, sequence, 1u);
}

static int rec_policy_load(const FxZ63PortState *port, FxZ63RecordPolicySet *policy) {
    if (!port || !policy)
        return 0;
    const FxZ63RecordHook *hook = &port->record_hook;
    const uint32_t count = (uint32_t)(sizeof(*policy) / sizeof(uint32_t));
    uint8_t *dst = (uint8_t *)policy;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    if (!sequence)
        return 0;
    for (uint32_t tries = 0u; tries < 8u; ++tries) {
        if (sequence & 1u) {
            sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
            continue;
        }
        if (!atomic_load_explicit(&hook->valid, memory_order_relaxed))
            return 0;
        for (uint32_t i = 0u; i < count; ++i) {
            uint32_t word = atomic_load_explicit(&hook->words[i], memory_order_relaxed);
            memcpy(dst + i * sizeof(word), &word, sizeof(word));
        }
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&hook->sequence, memory_order_acquire) == sequence)
            return 1;
        sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    }
    return 0;
}

static void rec_hook_retire_if_idle(FxZ63PortState *port) {
    if (!port || !atomic_load_explicit(&port->record_hook.detached, memory_order_acquire))
        return;
    const FxZ63RecordSession *s = &port->record;
    if (atomic_load_explicit(&s->phase, memory_order_acquire) != FX_Z63_RECORD_IDLE ||
        atomic_load_explicit(&s->auto_active, memory_order_acquire) ||
        atomic_load_explicit(&s->h265_open, memory_order_acquire) ||
        rec_ld8((uintptr_t)REC_FLAG) != 0u ||
        rec_ld32((uintptr_t)REC_HANDLE) != 0u)
        return;
    uint32_t sequence = rec_hook_begin(port);
    rec_hook_end(port, sequence, 0u);
    FxZ63RecordHook *hook = &port->record_hook;
    atomic_store_explicit(&hook->bound, 0u, memory_order_release);
    atomic_store_explicit(&hook->owner, 0u, memory_order_release);
    atomic_store_explicit(&hook->generation, 0u, memory_order_release);
    atomic_store_explicit(&hook->lease, 0u, memory_order_release);
    atomic_store_explicit(&hook->detached, 0u, memory_order_release);
}

void fx_z63_record_hook_reset(FxZ63PortState *port) {
    if (!port)
        return;
    FxZ63RecordHook *hook = &port->record_hook;
    if (atomic_load_explicit(&hook->valid, memory_order_acquire)) {
        const FxZ63RecordSession *s = &port->record;
        const int busy =
            atomic_load_explicit(&s->phase, memory_order_acquire) != FX_Z63_RECORD_IDLE ||
            atomic_load_explicit(&s->auto_active, memory_order_acquire) ||
            atomic_load_explicit(&s->h265_open, memory_order_acquire) ||
            rec_ld8((uintptr_t)REC_FLAG) != 0u ||
            rec_ld32((uintptr_t)REC_HANDLE) != 0u;
        if (busy) {
            atomic_store_explicit(&hook->detached, 1u, memory_order_release);
            return;
        }
    }
    uint32_t sequence = rec_hook_begin(port);
    rec_hook_end(port, sequence, 0u);
    atomic_store_explicit(&hook->bound, 0u, memory_order_release);
    atomic_store_explicit(&hook->owner, 0u, memory_order_release);
    atomic_store_explicit(&hook->generation, 0u, memory_order_release);
    atomic_store_explicit(&hook->lease, 0u, memory_order_release);
    atomic_store_explicit(&hook->detached, 0u, memory_order_release);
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

static int rec_choice_bits(const FxZ63RecordPolicySet *policy, uint32_t *type_out,
                           uint32_t *rate_out) {
    uint32_t type = rec_ld32((uintptr_t)REC_FILE_TYPE);
    uintptr_t size_slot = type == policy->file_type_h26510 ? REC_SIZE10 : REC_SIZE;
    uintptr_t rate_slot = type == policy->file_type_h26510 ? REC_RATE10 : REC_RATE;
    uint32_t rate = rec_ld32(rate_slot);
    if ((type != policy->file_type_h265 && type != policy->file_type_h26510) ||
        rec_ld32(size_slot) != policy->uhd_size ||
        rate < policy->rate_first || rate > policy->rate_last ||
        rec_ld32((uintptr_t)REC_MODE) != policy->mode_explicit)
        return 0;
    if (type_out) *type_out = type;
    if (rate_out) *rate_out = rate;
    return 1;
}

static int rec_choice_ok(const FxZ63RecordPolicySet *policy) {
    return rec_choice_bits(policy, 0, 0);
}

static int rec_explicit_h265(const FxZ63PortState *port, const FxZ63RecordPolicySet *policy,
                             uint32_t *type_out, uint32_t *rate_out) {
    uint32_t type = 0u, rate = 0u, kind = 0u, chosen = 0u;
    if (!port || !policy || !rec_choice_bits(policy, &type, &rate))
        return 0;
    if (!fx_z63_item51_opengate(port, type, &kind, &chosen) ||
        kind != policy->opengate_kind)
        return 0;
    if (rate != chosen || chosen < policy->rate_first || chosen > policy->rate_last)
        return 0;
    if (type_out) *type_out = type;
    if (rate_out) *rate_out = chosen;
    return 1;
}

static int rec_node_ok(uint32_t handle, uint32_t slot, uint32_t count,
                       const FxZ63RecordPolicySet *policy) {
    uint32_t index = handle & UINT32_C(0xffff);
    if (((handle >> 16) & UINT32_C(0xff)) != policy->handle_tag ||
        index >= policy->handle_index_max)
        return 0;
    uintptr_t node = (uintptr_t)rec_ld64(
        (uintptr_t)(REC_POOL50 + 8u + 8u * (uint64_t)index));
    if (!node)
        return 0;
    uint32_t bytes = rec_ld32(node + UINT32_C(0x10));
    uint32_t exact = slot * count;
    int header_ok = bytes == exact;
    if (!header_ok && slot == policy->stock_slot && count == policy->stock_count)
        header_ok = bytes == exact + policy->stock_header;
    return rec_ld32(node) == handle &&
           rec_ld64(node + 8u) == rec_ld64((uintptr_t)REC_BASE_WORD) &&
           header_ok &&
           rec_ld32(node + UINT32_C(0x18)) == slot &&
           rec_ld32(node + UINT32_C(0x1c)) == count;
}

static int rec_active_with_policy(const FxZ63RecordSession *s,
                                  const FxZ63RecordPolicySet *policy) {
    if (!s || !policy ||
        atomic_load_explicit(&s->phase, memory_order_acquire) != FX_Z63_RECORD_ACTIVE)
        return 0;
    uint32_t token = atomic_load_explicit(&s->token, memory_order_acquire);
    return token && rec_ld32((uintptr_t)REC_HANDLE) == token &&
           rec_ld8((uintptr_t)REC_FLAG) == 1u &&
           rec_ld32((uintptr_t)REC_MODE) == policy->mode_explicit;
}

int fx_z63_record_active(void) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (!port || !rec_policy_load(port, &policy))
        return 0;
    return rec_active_with_policy(&port->record, &policy);
}

static int rec_h265_active_with_policy(const FxZ63RecordSession *s,
                                       const FxZ63RecordPolicySet *policy) {
    if (!s || !policy || s->kind != policy->kind_h265 ||
        !atomic_load_explicit(&s->h265_open, memory_order_acquire))
        return 0;
    uint32_t flag = rec_ld8((uintptr_t)REC_FLAG);
    uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
    if (atomic_load_explicit(&s->auto_active, memory_order_acquire))
        return flag == 1u && handle != 0u &&
               handle == atomic_load_explicit(&s->handle, memory_order_acquire) &&
               rec_ld32((uintptr_t)REC_MODE) == policy->mode_explicit;
    return rec_active_with_policy(s, policy);
}

int fx_z63_record_h265_active(void) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (!port || !rec_policy_load(port, &policy))
        return 0;
    return rec_h265_active_with_policy(&port->record, &policy);
}

FxZ63RecordSession *fx_z63_record_session_state(void) {
    FxZ63PortState *port = fx_z63_port_state();
    return port ? &port->record : 0;
}

void fx_z63_record_session_init(FxZ63RecordSession *s) {
    if (!s) return;
    s->stock_slot = 0u;
    s->open_slot = 0u;
    s->stock_count = 0u;
    s->open_count = 0u;
}

static FxResult rec_reserve(uintptr_t cfg, uint32_t slot, uint32_t count, int latch,
                            const FxZ63RecordPolicySet *policy) {
    FxZ63RecordSession *s = fx_z63_record_session_state();
    if (!s || !policy)
        return FX_STATE;
    rec_st32((uintptr_t)REC_SLOT_WORD, slot);
    uint64_t result = fx_z63_record_stock_reserve(
        (uint64_t)cfg, count, 0u, 0u, 0u, 0u, 0u, 0u);
    rec_st32((uintptr_t)REC_SLOT_WORD, policy->stock_slot);
    if ((result & UINT64_C(1)) == 0u)
        return FX_IO;
    uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
    if (rec_ld8((uintptr_t)REC_FLAG) != 1u ||
        !rec_node_ok(handle, slot, count, policy)) {
        (void)fx_z63_record_stock_release();
        return FX_INTEGRITY;
    }
    atomic_store_explicit(&s->handle, handle, memory_order_release);
    if (latch) {
        atomic_store_explicit(&s->token, handle, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
        s->kind = policy->kind_h265;
        atomic_store_explicit(&s->h265_open, 1u, memory_order_release);
        fx_z63_movie_record_started(fx_z63_port_state());
    }
    return FX_OK;
}

static int rec_auto_eligible(uintptr_t cfg, uint32_t count,
                             const FxZ63RecordPolicySet *policy) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !policy || !policy->auto_enabled || !cfg ||
        count != policy->stock_count ||
        atomic_load_explicit(&port->record.phase, memory_order_acquire) != FX_Z63_RECORD_IDLE ||
        atomic_load_explicit(&port->record.auto_active, memory_order_acquire) ||
        atomic_load_explicit(&port->record.h265_open, memory_order_acquire) ||
        !rec_explicit_h265(port, policy, 0, 0))
        return 0;
    if (rec_ld32((uintptr_t)REC_MODE) != policy->mode_explicit ||
        rec_ld32((uintptr_t)REC_SLOT_WORD) != policy->stock_slot ||
        rec_ld8((uintptr_t)REC_FLAG) != 0u)
        return 0;
    if (rec_ld32(cfg + REC_CFG_STAGE_OFF) == policy->stage_reject)
        return 0;
#ifndef FX_Z63_RECORD_HOST
    uintptr_t table = (uintptr_t)rec_ld64((uintptr_t)REC_TABLE2);
    if (!table || (uintptr_t)rec_ld64(table + REC_TABLE2_SPAN) != (uintptr_t)REC_REC50)
        return 0;
#endif
    return 1;
}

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

static void rec_video_give(FxZ63PortState *port) {
    if (atomic_load_explicit(&port->record.phase, memory_order_acquire) == FX_Z63_RECORD_IDLE)
        fx_z63_movie_record_stopped(port);
    rec_lock_give(port);
}

static FxResult rec_begin_locked(FxPlatformOwner *owner, uint64_t token,
                                 const FxZ63RecordPolicySet *policy) {
    FxZ63RecordSession *s = fx_z63_record_session_state();
    if (!s) return FX_STATE;
    if (!owner || !token || !(owner->capabilities & FX_SDK_BINDING))
        return FX_ARGUMENT;
    if (!policy) return FX_CAPABILITY;
    if (!rec_ready()) return FX_INTERRUPTED;
    if (atomic_load_explicit(&s->auto_active, memory_order_acquire)) return FX_BUSY;
    uint32_t phase = atomic_load_explicit(&s->phase, memory_order_acquire);
    if (rec_bound(s) && !rec_owner_ok(s, owner, token)) return FX_STALE;
    if (phase == FX_Z63_RECORD_ACTIVE || phase == FX_Z63_RECORD_ARMED) return FX_BUSY;
    if (rec_ld32((uintptr_t)REC_MOVIE_STATE) != 0u) return FX_BUSY;
    if (!rec_choice_ok(policy)) return FX_CAPABILITY;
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
    if (!rec_node_ok(handle, policy->stock_slot, policy->stock_count, policy))
        return FX_STATE;
    if (!rec_explicit_h265(fx_z63_port_state(), policy, 0, 0)) {
        rec_bind(s, owner, token);
        atomic_store_explicit(&s->token, handle, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
        s->kind = policy->kind_h265;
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
    FxResult result = rec_reserve(cfg, policy->open_slot, policy->open_count, 1, policy);
    if (result != FX_OK) {
        (void)rec_reserve(cfg, policy->stock_slot, policy->stock_count, 0, policy);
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
    FxZ63RecordPolicySet policy;
    const int have_policy = rec_policy_load(port, &policy);
    if (!rec_lock_take(port)) return FX_BUSY;
    FxResult result = rec_begin_locked(owner, token, have_policy ? &policy : 0);
    rec_video_give(port);
    return result;
}

static FxResult rec_stop_locked(FxPlatformOwner *owner, uint64_t token,
                                const FxZ63RecordPolicySet *policy) {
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
    if (!policy) return FX_CAPABILITY;
    if (rec_ld32((uintptr_t)REC_MOVIE_STATE) != 0u) return FX_BUSY;
    if (!rec_active_with_policy(s, policy)) {
        atomic_store_explicit(&s->token, 0u, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        rec_unbind(s);
        return FX_OK;
    }
    int open = atomic_load_explicit(&s->h265_open, memory_order_acquire) != 0u;
    uint32_t slot = open ? policy->open_slot : policy->stock_slot;
    uint32_t count = open ? policy->open_count : policy->stock_count;
    if (!rec_node_ok(rec_ld32((uintptr_t)REC_HANDLE), slot, count, policy))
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
    FxZ63RecordPolicySet policy;
    const int have_policy = rec_policy_load(port, &policy);
    if (!rec_lock_take(port)) return FX_BUSY;
    FxResult result = rec_stop_locked(owner, token, have_policy ? &policy : 0);
    rec_video_give(port);
    rec_hook_retire_if_idle(port);
    return result;
}

uint64_t fx_z63_record_release(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_record_stock_release();
    FxZ63PortState *port = fx_z63_port_state();
    if (FX_WEAK_HOOK_PRESENT(fx_z63_prores_stop_drained))
        fx_z63_prores_stop_drained(port, rec_ld32((uintptr_t)REC_MOVIE_STATE));
    if (!port) return result;
    if (!rec_lock_take(port)) return result;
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
        s->kind = FX_Z63_RECORD_KIND_NONE;
    }
    rec_hook_retire_if_idle(port);
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    rec_video_give(port);
    return result;
}

FxResult fx_z63_record_session_status(Z63RecordStatus *status) {
    if (!status) return FX_ARGUMENT;
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordSession *s = port ? &port->record : 0;
    if (!port || !s) return FX_STATE;
    FxZ63RecordPolicySet policy;
    const int have_policy = rec_policy_load(port, &policy);
    uint32_t phase = atomic_load_explicit(&s->phase, memory_order_acquire);
    status->phase = phase;
    status->token = atomic_load_explicit(&s->token, memory_order_acquire);
    status->handle = rec_ld32((uintptr_t)REC_HANDLE);
    status->slot = phase == FX_Z63_RECORD_ACTIVE && have_policy
        ? policy.open_slot
        : (have_policy ? policy.stock_slot : rec_ld32((uintptr_t)REC_SLOT_WORD));
    status->count = phase == FX_Z63_RECORD_ACTIVE && have_policy
        ? policy.open_count
        : (have_policy ? policy.stock_count : 0u);
    status->cfg_lo = s->cfg_lo;
    status->cfg_hi = s->cfg_hi;
    status->result = atomic_load_explicit(&s->result, memory_order_acquire);
    status->revision = rec_revision(port);
    status->bound = rec_bound(s) ? 1u : 0u;
    status->active = (phase != FX_Z63_RECORD_IDLE ||
        atomic_load_explicit(&s->auto_active, memory_order_acquire) ||
        atomic_load_explicit(&s->h265_open, memory_order_acquire)) ? 1u : 0u;
    status->reserved = 0u;
    return FX_OK;
}

static FxResult rec_owner_close(FxPlatformOwner *owner, uint64_t token) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordSession *s = port ? &port->record : 0;
    if (!port || !s) return FX_STATE;
    if (!rec_bound(s)) return FX_OK;
    if (!rec_owner_ok(s, owner, token)) return FX_STALE;
    FxZ63RecordPolicySet policy;
    const int have_policy = rec_policy_load(port, &policy);
    uint32_t phase = atomic_load_explicit(&s->phase, memory_order_acquire);
    if (phase == FX_Z63_RECORD_ACTIVE && rec_ld32((uintptr_t)REC_MOVIE_STATE) != 0u) {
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
    if (!have_policy || !rec_active_with_policy(s, &policy)) {
        atomic_store_explicit(&s->token, 0u, memory_order_release);
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        rec_unbind(s);
        return FX_OK;
    }
    int open = atomic_load_explicit(&s->h265_open, memory_order_acquire) != 0u;
    if (!rec_node_ok(rec_ld32((uintptr_t)REC_HANDLE),
                     open ? policy.open_slot : policy.stock_slot,
                     open ? policy.open_count : policy.stock_count, &policy))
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

static FxResult rec_publish_policy(FxZ63PortState *port, FxPlatformOwner *owner,
                                   uint64_t token, const FxZ63RecordPolicySet *policy) {
    if (!owner || !token) return FX_ARGUMENT;
    if (policy->expected_revision != rec_revision(port))
        return FX_STALE;
    if (!rec_policy_valid(policy))
        return FX_ARGUMENT;
    FxZ63RecordHook *hook = &port->record_hook;
    if (atomic_load_explicit(&hook->bound, memory_order_acquire) &&
        !atomic_load_explicit(&hook->detached, memory_order_acquire) &&
        (atomic_load_explicit(&hook->lease, memory_order_acquire) != token ||
         atomic_load_explicit(&hook->owner, memory_order_acquire) != owner->owner ||
         atomic_load_explicit(&hook->generation, memory_order_acquire) != owner->generation))
        return FX_STALE;
    rec_policy_publish(port, policy);
    atomic_store_explicit(&hook->owner, owner->owner, memory_order_release);
    atomic_store_explicit(&hook->generation, owner->generation, memory_order_release);
    atomic_store_explicit(&hook->lease, token, memory_order_release);
    atomic_store_explicit(&hook->bound, 1u, memory_order_release);
    atomic_store_explicit(&hook->detached, 0u, memory_order_release);
    return FX_OK;
}

FxResult fx_z63_record_resource(uint32_t resource_op, FxPlatformOwner *owner, uint64_t token,
                                uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a) {
    if (!owner || !cookie) return FX_ARGUMENT;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return FX_STATE;
    if (resource_op == FX_RESOURCE_ATTACH) {
        if (!token || !(owner->capabilities & FX_SDK_BINDING)) return FX_CAPABILITY;
        if (*cookie) return FX_BUSY;
        *cookie = token;
        return FX_OK;
    }
    if (resource_op == FX_RESOURCE_DETACH || resource_op == FX_RESOURCE_PANIC) {
        if (*cookie != token) return FX_STALE;
        if (!rec_lock_take(port)) return FX_BUSY;
        FxResult result = rec_owner_close(owner, token);
        rec_video_give(port);
        int policy_owner = atomic_load_explicit(&port->record_hook.bound, memory_order_acquire) &&
            atomic_load_explicit(&port->record_hook.lease, memory_order_acquire) == token &&
            atomic_load_explicit(&port->record_hook.owner, memory_order_acquire) == owner->owner &&
            atomic_load_explicit(&port->record_hook.generation, memory_order_acquire) == owner->generation;
        if (policy_owner) {
            atomic_store_explicit(&port->record_hook.detached, 1u, memory_order_release);
            rec_hook_retire_if_idle(port);
        }
        if (resource_op == FX_RESOURCE_DETACH && result == FX_OK)
            *cookie = 0u;
        return result;
    }
    if (resource_op != FX_RESOURCE_CALL) return FX_ARGUMENT;
    if (*cookie != token) return FX_STALE;
    if (!q || !a || q->arg[3]) return FX_ARGUMENT;
    if (q->arg[2] > UINT64_C(0xffffffff)) return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    FxResult result;
    if (op == FX_Z63_RECORD_POLICY) {
        FxZ63RecordPolicySet policy;
        if (q->bytes != (uint32_t)sizeof(policy)) return FX_ARGUMENT;
        memcpy(&policy, q->data, sizeof(policy));
        result = rec_publish_policy(port, owner, token, &policy);
        if (result == FX_OK) {
            uint32_t revision = rec_revision_bump(port);
            a->value[0] = revision;
            port->record.result = (uint32_t)FX_OK;
        }
        atomic_store_explicit(&port->record_hook.last_result, (uint32_t)result,
                              memory_order_release);
        return result;
    }
    if (op == FX_Z63_RECORD_BEGIN) {
        if (q->bytes) return FX_ARGUMENT;
        result = fx_z63_record_session_begin(owner, token);
        if (result != FX_OK) return result;
    } else if (op == FX_Z63_RECORD_STOP) {
        if (q->bytes) return FX_ARGUMENT;
        result = fx_z63_record_session_stop(owner, token);
        if (result != FX_OK) return result;
    } else if (op != FX_Z63_RECORD_STATUS || q->bytes) {
        return FX_ARGUMENT;
    }
    Z63RecordStatus status;
    result = fx_z63_record_session_status(&status);
    if (result == FX_OK) {
        memcpy(a->data, &status, sizeof(status));
        a->bytes = sizeof(status);
    }
    atomic_store_explicit(&port->record_hook.last_result, (uint32_t)result,
                          memory_order_release);
    return result;
}

/* Every reservation enters here under video_lock: the stock call reads the
 * shared slot word, so the temporary open-slot swap is serialized with all
 * other reservations and with session begin/stop. A missing policy leaves the
 * stock reservation and geometry untouched (fail closed). */
static uint64_t rec_resv_locked(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7,
                                const FxZ63RecordPolicySet *policy) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordSession *s = port ? &port->record : 0;
    if (!s || !policy) return fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
    /* The release of the last recording may have missed the lock. */
    if (atomic_load_explicit(&s->auto_active, memory_order_acquire) &&
        rec_ld8((uintptr_t)REC_FLAG) == 0u && rec_ld32((uintptr_t)REC_HANDLE) == 0u) {
        atomic_store_explicit(&s->auto_active, 0u, memory_order_release);
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        atomic_store_explicit(&s->handle, 0u, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
    }
    if (atomic_load_explicit(&s->phase, memory_order_acquire) == FX_Z63_RECORD_ACTIVE ||
        atomic_load_explicit(&s->auto_active, memory_order_acquire) ||
        atomic_load_explicit(&s->h265_open, memory_order_acquire))
        return fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
    if (rec_auto_eligible((uintptr_t)a0, (uint32_t)a1, policy)) {
        atomic_store_explicit(&s->auto_active, 0u, memory_order_release);
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        atomic_store_explicit(&s->handle, 0u, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        rec_st32((uintptr_t)REC_SLOT_WORD, policy->open_slot);
        uint64_t result = fx_z63_record_stock_reserve(
            a0, policy->open_count, a2, a3, a4, a5, a6, a7);
        rec_st32((uintptr_t)REC_SLOT_WORD, policy->stock_slot);
        uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
        if ((result & UINT64_C(1)) != 0u &&
            rec_ld8((uintptr_t)REC_FLAG) == 1u && handle &&
            rec_node_ok(handle, policy->open_slot, policy->open_count, policy)) {
            atomic_store_explicit(&s->handle, handle, memory_order_release);
            s->kind = policy->kind_h265;
            atomic_store_explicit(&s->h265_open, 1u, memory_order_release);
            atomic_store_explicit(&s->auto_active, 1u, memory_order_release);
            atomic_store_explicit(&s->result, (uint32_t)FX_OK, memory_order_release);
            fx_z63_movie_record_started(port);
            return result;
        }
        if (rec_ld8((uintptr_t)REC_FLAG) == 1u)
            (void)fx_z63_record_stock_release();
        atomic_store_explicit(&s->result, (uint32_t)FX_IO, memory_order_release);
        return fx_z63_record_stock_reserve(
            a0, policy->stock_count, a2, a3, a4, a5, a6, a7);
    }
    if (a1 == policy->stock_count &&
        rec_ld32((uintptr_t)REC_MODE) == policy->mode_explicit &&
        rec_ld32((uintptr_t)REC_SLOT_WORD) == policy->stock_slot) {
        s->cfg_lo = rec_cfg_lo((uintptr_t)a0);
        s->cfg_hi = rec_cfg_hi((uintptr_t)a0);
    }
    if (atomic_load_explicit(&s->phase, memory_order_acquire) == FX_Z63_RECORD_ARMED &&
        a1 == policy->stock_count && rec_choice_ok(policy) &&
        rec_explicit_h265(port, policy, 0, 0)) {
        rec_st32((uintptr_t)REC_SLOT_WORD, policy->open_slot);
        uint64_t result = fx_z63_record_stock_reserve(
            a0, policy->open_count, a2, a3, a4, a5, a6, a7);
        rec_st32((uintptr_t)REC_SLOT_WORD, policy->stock_slot);
        if ((result & UINT64_C(1)) != 0u) {
            uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
            if (rec_ld8((uintptr_t)REC_FLAG) == 1u &&
                rec_node_ok(handle, policy->open_slot, policy->open_count, policy)) {
                atomic_store_explicit(&s->handle, handle, memory_order_release);
                atomic_store_explicit(&s->token, handle, memory_order_release);
                atomic_store_explicit(&s->phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
                s->kind = policy->kind_h265;
                atomic_store_explicit(&s->h265_open, 1u, memory_order_release);
                fx_z63_movie_record_started(port);
                return result;
            }
            if (rec_ld8((uintptr_t)REC_FLAG) == 1u)
                (void)fx_z63_record_stock_release();
        }
        atomic_store_explicit(&s->phase, FX_Z63_RECORD_IDLE, memory_order_release);
        s->kind = FX_Z63_RECORD_KIND_NONE;
        atomic_store_explicit(&s->h265_open, 0u, memory_order_release);
        atomic_store_explicit(&s->result, (uint32_t)FX_IO, memory_order_release);
        return fx_z63_record_stock_reserve(
            a0, policy->stock_count, a2, a3, a4, a5, a6, a7);
    }
    if (atomic_load_explicit(&s->phase, memory_order_acquire) == FX_Z63_RECORD_ARMED &&
        a1 == policy->stock_count && rec_choice_ok(policy)) {
        uint64_t result = fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
        uint32_t handle = rec_ld32((uintptr_t)REC_HANDLE);
        if ((result & UINT64_C(1)) != 0u &&
            rec_ld8((uintptr_t)REC_FLAG) == 1u &&
            rec_node_ok(handle, policy->stock_slot, policy->stock_count, policy)) {
            atomic_store_explicit(&s->handle, handle, memory_order_release);
            atomic_store_explicit(&s->token, handle, memory_order_release);
            atomic_store_explicit(&s->phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
            s->kind = policy->kind_h265;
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
    /* Record without the 3:2 changes rather than not at all. */
    if (!rec_lock_take(port)) return fx_z63_record_stock_reserve(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63RecordPolicySet policy;
    const int have_policy = rec_policy_load(port, &policy);
    uint64_t result = rec_resv_locked(a0, a1, a2, a3, a4, a5, a6, a7,
                                      have_policy ? &policy : 0);
    rec_lock_give(port);
    return result;
}

uint64_t fx_z63_record_pair(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (port && rec_policy_load(port, &policy) &&
        rec_h265_active_with_policy(&port->record, &policy) &&
        a0 == policy.pair_key)
        return (uint64_t)(uintptr_t)port->record_hook.pair_open;
    return fx_z63_record_stock_pair(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_record_reg(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (port && a1 && rec_policy_load(port, &policy) &&
        rec_h265_active_with_policy(&port->record, &policy)) {
        uintptr_t d = (uintptr_t)a1;
        for (uint32_t i = 0u; i < FX_Z63_RECORD_REG_RULES; ++i) {
            if (rec_ld32(d + 0x20u) == policy.reg_in_size[i] &&
                rec_ld16(d + 0x24u) == (uint16_t)policy.reg_in_half[i] &&
                rec_ld16(d + 0x30u) == (uint16_t)policy.reg_in_rows[i]) {
                rec_st32(d + 0x20u, policy.reg_out_size[i]);
                rec_st32(d + 0x28u, policy.reg_out_half[i]);
                rec_st16(d + 0x30u, (uint16_t)policy.reg_out_rows[i]);
                break;
            }
        }
    }
    return fx_z63_record_stock_writer(a0, a1, a2, a3, a4, a5, a6, a7);
}

static uint32_t rec_bld_size(const FxZ63RecordPolicySet *policy, uint32_t value) {
    for (uint32_t i = 0u; i < FX_Z63_RECORD_SIZE_RULES; ++i)
        if (value == policy->bld_size_in[i]) return policy->bld_size_out[i];
    return 0u;
}

static uint32_t rec_bld_half(const FxZ63RecordPolicySet *policy, uint32_t value) {
    for (uint32_t i = 0u; i < FX_Z63_RECORD_HALF_RULES; ++i)
        if (value == policy->bld_half_in[i]) return policy->bld_half_out[i];
    return 0u;
}

uint64_t fx_z63_record_bld(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (port && a1 && rec_policy_load(port, &policy) &&
        rec_h265_active_with_policy(&port->record, &policy)) {
        uintptr_t d = (uintptr_t)a1;
        uint32_t rows = rec_ld32(d + 0x30u);
        uint32_t size = rec_ld32(d + 0x20u);
        uint32_t half = rec_bld_half(&policy, rec_ld32(d + 0x28u));
        uint32_t out_size = rec_bld_size(&policy, size);
        int low = rows == policy.bld_rows_low[0] || rows == policy.bld_rows_low[1];
        if (low && half && out_size) {
            rec_st32(d + 0x20u, out_size);
            rec_st32(d + 0x28u, half);
            rec_st32(d + 0x30u, policy.bld_rows_out);
        } else if (rows == policy.bld_rows_high && half && out_size &&
                   rec_ld32(d + 0x58u) == policy.bld_extra_in) {
            rec_st32(d + 0x20u, out_size);
            rec_st32(d + 0x28u, half);
            rec_st32(d + 0x30u, policy.bld_rows_out_low);
            rec_st32(d + 0x58u, policy.bld_extra_out);
        }
    }
    return fx_z63_record_stock_writer(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_record_stop(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t surface) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (port && rec_policy_load(port, &policy) &&
        rec_h265_active_with_policy(&port->record, &policy) &&
        a1 == policy.stop_open_arg && surface &&
        rec_ld32((uintptr_t)surface + 4u) == (uint32_t)a0 &&
        rec_ld16((uintptr_t)surface + UINT32_C(0x12)) ==
            (uint16_t)policy.stop_surface_rows)
        a1 = policy.stop_stock_arg;
    return fx_z63_record_stock_stop(a0, a1, a2, a3, 0u, 0u, 0u, 0u);
}

static int rec_apart(uintptr_t in, uintptr_t out) {
    return in && out && (out + 4u <= in || out >= in + 0x28u);
}

static void rec_rows(uintptr_t out, const FxZ63RecordPolicySet *policy) {
    if (rec_ld16(out) == (uint16_t)policy->geom_width &&
        rec_ld16(out + 2u) == (uint16_t)policy->geom_height_in)
        rec_st16(out + 2u, (uint16_t)policy->geom_height_out);
}

uint64_t fx_z63_record_ead0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint32_t sel = in ? rec_ld32(in + 8u) : 1u;
    uint32_t idx = in ? rec_ld32(in + 4u) : 0u;
    uint64_t result = fx_z63_record_stock_ead0(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (port && rec_policy_load(port, &policy) &&
        rec_apart(in, out) &&
        (sel ? idx == policy.geom_sel_idx : idx == policy.geom_default_idx) &&
        rec_h265_active_with_policy(&port->record, &policy))
        rec_rows(out, &policy);
    return result;
}

uint64_t fx_z63_record_eb14(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint32_t idx = in ? rec_ld32(in + 4u) : 0u;
    uint64_t result = fx_z63_record_stock_eb14(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (port && rec_policy_load(port, &policy) &&
        rec_apart(in, out) && idx == policy.geom_default_idx &&
        rec_h265_active_with_policy(&port->record, &policy))
        rec_rows(out, &policy);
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
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (port && rec_policy_load(port, &policy) &&
        k0 == policy.rate_k0 && k1 <= policy.rate_k1_max &&
        k2 == policy.rate_k2 &&
        k3 >= policy.rate_first && k3 <= policy.rate_last &&
        dst && rec_ld32(dst + 8u) == policy.rate_in_rows &&
        rec_h265_active_with_policy(&port->record, &policy))
        rec_st32(dst + 8u, policy.rate_out_rows);
    return result;
}

uint64_t fx_z63_record_nctg(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t context = (uintptr_t)a0, record = (uintptr_t)a1;
    uint32_t mode = context ? rec_ld32(context + 0x0cu) : 0u;
    uint32_t proxy = context ? *(const volatile uint8_t *)(context + 0xecu) : 1u;
    uint64_t result = fx_z63_record_stock_nctg(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63RecordPolicySet policy;
    if (port && rec_policy_load(port, &policy) && record &&
        proxy == policy.nctg_proxy && mode == policy.nctg_mode &&
        rec_h265_active_with_policy(&port->record, &policy) &&
        rec_ld32(record + UINT32_C(0xc4)) == policy.nctg_in)
        rec_st32(record + UINT32_C(0xc4), policy.nctg_out);
    return result;
}

#include "sdk_services/z63_gate_ops.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

static int paired_hdr_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ROLLBACK) {
        if (atomic_load_explicit(&port->record.phase, memory_order_acquire) == FX_Z63_RECORD_ARMED)
            atomic_store_explicit(&port->record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
        atomic_store_explicit(&port->record.bound, 0u, memory_order_release);
    } else if (op == Z63_GATE_OP_RESET) {
        port->record.cfg_lo = 0u;
        port->record.cfg_hi = 0u;
    } else if (op == Z63_GATE_OP_IS_ENABLED) {
        return port && atomic_load_explicit(&port->record.bound, memory_order_acquire) != 0u;
    }
    return 0;
}

Z63_GATE_REGISTER_FEATURE(paired_hdr, {
    .id_code = Z63_FEATURE_PAIRED_HDR,
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET | Z63_GATE_HAS_IS_ENABLED,
    .control = paired_hdr_gate_ctrl,
});
