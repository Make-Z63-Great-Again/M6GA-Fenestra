/* z63.raw.precapture v1 PIE-safe module service for Nikon Z6III C2.01.
 * Ported from origin/thin-all-20261223 (sdk_services/z63_raw_precapture.c).
 * All raw firmware addresses reside in raw_precapture_addrs.h (R-ARCH-11). */
#include "raw_precapture_internal.h"
#include "video_color_ready.h"
#include "recording_state.h"
#include "../z63_ext_abi.h"

/* The dial can outrun CONFIGURE. Only the confirmed HSFC mode (3..6) is armed. */
enum { PC_C120_STANDBY = 0x100u | PC_RELEASE_C120 };
/* A single compare/exchange publishes the plan (low word) or attaches the
 * picker. Revocation advances the generation even if no plan was active. */
#define PC_UI_ATTACHED (UINT64_C(1) << 32)
#define PC_GENERATION  (UINT64_C(1) << 33)
static _Atomic uint64_t s_pc_plan_release;

static uint64_t pc_state(void)
{
    return atomic_load_explicit(&s_pc_plan_release, memory_order_acquire);
}

uint32_t fxi_pc_epoch(void)
{
    return (uint32_t)(pc_state() >> 33);
}
static FxZ63PcRing s_ring;
static _Atomic uint32_t s_pc_mark_calls;
static _Atomic uint32_t s_pc_admit_calls;
static _Atomic uint32_t s_pc_admit_fail_why;
static _Atomic uint32_t s_pc_last_rel, s_pc_last_qual, s_pc_last_comp;
static _Atomic uint32_t s_pc_mode_not_jpeg, s_pc_mark_no_raw;
static _Atomic uint32_t s_pc_plan_clear_count, s_pc_plan_clear_why;
static _Atomic uint32_t s_pc_strip_logged;
static _Atomic uint32_t s_pc_strip_dims, s_pc_strip_raw48;
static _Atomic uint32_t s_pc_strip_pay_lo, s_pc_strip_pay_hi;

static const struct { uint64_t at; uint32_t stock; } k_pc_sites[] = {
    {Z63_PC_MARK_SITE,         Z63_PC_MARK_STOCK},
    {Z63_PC_KEEP_SITE,         Z63_PC_KEEP_STOCK},
    {Z63_PC_RESTORE_SITE,      Z63_PC_RESTORE_STOCK},
    {Z63_PC_FILL_SITE,         Z63_PC_FILL_STOCK},
    {Z63_PC_SHOT_SITE,         Z63_PC_SHOT_STOCK},
    {Z63_PC_SHOT_HS_SITE,      Z63_PC_SHOT_HS_STOCK},
};

uint32_t fx_z63_raw_pc_routes_check(int32_t *detail)
{
    for (uint32_t i = 0u; i < (uint32_t)(sizeof k_pc_sites / sizeof *k_pc_sites); ++i) {
        const uint32_t r = fw_route(k_pc_sites[i].at, k_pc_sites[i].stock);
        if (r == FW_ROUTE_READY) continue;
        if (detail) *detail = (int32_t)i + 1;
        return r;
    }
    if (detail) *detail = 0;
    return FW_ROUTE_READY;
}

static uint32_t pc_authorized(void)
{
    const uint32_t release = (uint32_t)pc_state();
    return release && video_feature_on(Z63_FEATURE_RAW_PRECAPTURE) &&
           fx_z63_recording_phase() == FX_Z63_RECORDING_IDLE ? release : 0u;
}

/* A prepared JPEG is idle for update and switch requests. The very first
 * real RAW selection blocks them, even before the next WLM poll. */
uint32_t fxi_pc_plan_release(void)
{
    const uint32_t epoch = fxi_pc_epoch();
    uint32_t plan = pc_authorized();
    if (plan == PC_C120_STANDBY)
        plan = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_QUALITY) <= FX_Z63_RAW_PRECAPTURE_FRAME_RAW &&
               fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_RELEASE) == PC_RELEASE_C120 ? PC_RELEASE_C120 : 0u;
    return epoch == fxi_pc_epoch() ? plan : 0u;
}

FxZ63PcRing *fxi_pc_ring_ptr(void)
{
    /* Pins belong to in-flight frames. Clearing the plan never orphans them;
     * restore/fill hand each kept strip back to stock teardown. */
    return &s_ring;
}

void fxi_pc_note_strip(uint32_t dims, uint32_t raw48, uint64_t pay, int refused)
{
    if (refused || !atomic_exchange_explicit(&s_pc_strip_logged, 1u, memory_order_acq_rel)) {
        atomic_store_explicit(&s_pc_strip_dims, dims, memory_order_relaxed);
        atomic_store_explicit(&s_pc_strip_raw48, raw48, memory_order_relaxed);
        atomic_store_explicit(&s_pc_strip_pay_lo, (uint32_t)pay, memory_order_relaxed);
        atomic_store_explicit(&s_pc_strip_pay_hi, (uint32_t)(pay >> 32), memory_order_relaxed);
    }
}

void fxi_pc_note_mark_call(void)
{
    atomic_fetch_add_explicit(&s_pc_mark_calls, 1u, memory_order_relaxed);
}

void fxi_pc_note_admit_inputs(uint32_t rel, uint32_t qual, uint32_t comp)
{
    atomic_fetch_add_explicit(&s_pc_admit_calls, 1u, memory_order_relaxed);
    atomic_store_explicit(&s_pc_last_rel, rel, memory_order_relaxed);
    atomic_store_explicit(&s_pc_last_qual, qual, memory_order_relaxed);
    atomic_store_explicit(&s_pc_last_comp, comp, memory_order_relaxed);
}

void fxi_pc_note_admit_why(uint32_t why)
{
    atomic_store_explicit(&s_pc_admit_fail_why, why, memory_order_release);
}

void fxi_pc_note_mode_not_jpeg(void)
{
    atomic_fetch_add_explicit(&s_pc_mode_not_jpeg, 1u, memory_order_relaxed);
}

void fxi_pc_note_mark_no_raw(void)
{
    atomic_fetch_add_explicit(&s_pc_mark_no_raw, 1u, memory_order_relaxed);
}

void fx_z63_pc_note_clear(uint32_t why)
{
    atomic_fetch_add_explicit(&s_pc_plan_clear_count, 1u, memory_order_relaxed);
    atomic_store_explicit(&s_pc_plan_clear_why, why, memory_order_release);
}

uint32_t fxi_pc_stock_hsfc_values(uint32_t hdr, uint32_t raw, uint32_t release)
{
    return (hdr == 1u && raw == 0u && (release - 3u) < 4u) ? 1u : 0u;
}

/* Preserve stock read order. Single and timer can retain the last HSFC code. */
int fxi_pc_he_release(uint32_t release, uint32_t compression)
{
    return (release - 3u) < 4u && (compression == 3u || compression == 4u);
}

FxZ63PcRing *fx_z63_pc_ring(void)
{
    return fxi_pc_ring_ptr();
}

FxZ63PcRingResult fx_z63_pc_ring_pin(FxZ63PcRing *ring,
                                     uintptr_t strip, uint64_t tag)
{
    if (!ring || !strip) return FX_Z63_PC_RING_INVALID;
    for (uint32_t i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i)
        if (ring->pins[i].strip == strip) return FX_Z63_PC_RING_DUPLICATE;
    for (uint32_t i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == 0u) {
            ring->pins[i].strip = strip;
            ring->pins[i].tag = tag;
            ++ring->used;
            return FX_Z63_PC_RING_OK;
        }
    }
    ++ring->rejected;
    return FX_Z63_PC_RING_FULL;
}

uintptr_t fx_z63_pc_ring_unpin(FxZ63PcRing *ring, uintptr_t strip)
{
    if (!ring || !strip) return 0u;
    for (uint32_t i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == strip) {
            ring->pins[i].strip = 0u;
            ring->pins[i].tag = 0u;
            --ring->used;
            return strip;
        }
    }
    return 0u;
}

int fx_z63_pc_ring_holds(const FxZ63PcRing *ring, uintptr_t strip)
{
    if (!ring || !strip) return 0;
    for (uint32_t i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i)
        if (ring->pins[i].strip == strip) return 1;
    return 0;
}

/* The two i-menu layouts and the live-view quality widget share this
 * eligibility check. Only the picker dispatchers select a 13-item list.
 * The recorder and the global HSFC predicate always use stock values. */
static uint32_t pc_picker_release(void)
{
    if (!(pc_state() & PC_UI_ATTACHED) ||
        !video_feature_on(Z63_FEATURE_RAW_PRECAPTURE)) return 0;
    const uint32_t release = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_RELEASE);
    return fxi_pc_he_release(release, fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_COMPRESSION)) ? release : 0u;
}

uint32_t fx_z63_pc_ui_hsfc(void)
{
    const uint32_t stock = fx_z63_pc_stock_hsfc();
    return stock && pc_picker_release() ? 0u : stock;
}

/* The C-mode JPEG tier and priority normally come from the independent
 * two-choice HSFC setting. Bracket the stock frame read with the picker's
 * actual settings. On a dial change, a failed read or a different job keep
 * the stock result. Never modify a setting, the RAW plan or a queued frame. */
int32_t fx_z63_pc_shot_read(const uint32_t *keys, uint32_t *values, uint32_t count)
{
    enum { DRIVE, LOSSLESS, RELEASE, COMP, TYPE, TIER, STAR, HS_TIER, N };
    static const uint32_t pick[N] = {
        FX_Z63_PC_KEY_HDR, FX_Z63_PC_KEY_RAW_LOSSLESS, FX_Z63_PC_KEY_RELEASE,
        FX_Z63_PC_KEY_COMPRESSION, FX_Z63_PC_KEY_QUALITY, FX_Z63_PC_KEY_JPEG_TIER,
        FX_Z63_PC_KEY_STAR, Z63_PC_HS_JPEG_TIER
    };
    uint32_t before[N], after[N];
    const uint64_t state = pc_state();
    const int eligible = (state & PC_UI_ATTACHED) && count == 15u && keys && values &&
        keys[5] == 0x272bu && keys[6] == 0x272du && keys[7] == 0x272eu &&
        keys[8] == 0x272cu && video_feature_on(Z63_FEATURE_RAW_PRECAPTURE) &&
        fx_z63_pc_stock_shot_get(pick, before, N) == 0 &&
        fxi_pc_stock_hsfc_values(before[DRIVE], before[LOSSLESS], before[RELEASE]) &&
        fxi_pc_he_release(before[RELEASE], before[COMP]) &&
        (before[TYPE] == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG ||
         before[TYPE] == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG) &&
        before[TIER] <= 2u && before[STAR] <= 1u && before[HS_TIER] <= 1u;
    const int32_t rc = fx_z63_pc_stock_shot_get(keys, values, count);
    if (!eligible || rc || values[5] != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG ||
        values[6] != before[HS_TIER] || values[7] ||
        fx_z63_pc_stock_shot_get(pick, after, N) != 0)
        return rc;
    for (unsigned i = 0; i < N; ++i)
        if (after[i] != before[i]) return rc;
    if (video_feature_on(Z63_FEATURE_RAW_PRECAPTURE) && pc_state() == state) {
        values[6] = before[TIER];
        values[7] = before[STAR];
    }
    return rc;
}

/* Stock display codes: RAW + JPEG 0..2, RAW 3, JPEG 5..7. Never
 * substitute a JPEG-only choice for an invalid or unknown combination. */
static uint32_t pc_display_quality(uint32_t type, uint32_t tier)
{
    if (tier > 2u) return UINT32_MAX;
    if (type == FX_Z63_RAW_PRECAPTURE_FRAME_RAW) return 3u;
    if (type == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG) return tier;
    if (type == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG) return 5u + tier;
    return UINT32_MAX;
}

#include "raw_precapture_capacity.h"

uint32_t fx_z63_pc_icon_read(uint32_t key)
{
    const uint32_t stock = fx_z63_pc_stock_setting_get(key);
    if ((key != FX_Z63_PC_KEY_EFF_QUALITY && key != FX_Z63_PC_KEY_EFF_STAR) ||
        !pc_picker_release() || !fx_z63_pc_stock_hsfc()) return stock;
    const uint32_t type = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_QUALITY);
    const uint32_t tier = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_JPEG_TIER);
    const uint32_t star = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_STAR);
    const uint32_t quality = pc_display_quality(type, tier);
    if (quality == UINT32_MAX || star > 1u) return stock;
    return key == FX_Z63_PC_KEY_EFF_STAR ? star : quality;
}

/* C2.01 stills live view copies slots 4 and 5 into widget 0x36 before
 * comparing the previous frame. Use the corresponding selection in this
 * very snapshot. The shared batch reader, other displays, recorder and
 * size keys stay untouched. This stock wrapper returns 1 on success. */
uint32_t fx_z63_pc_preview_read(const uint32_t *keys, uint32_t *values, uint32_t count)
{
    enum { Q = 4, STAR = 5, PICK_STAR = 285, TYPE = 313, TIER = 314, COUNT = 441 };
    const uint32_t ok = fx_z63_pc_stock_display_get(keys, values, count);
    if (ok != 1u || count != COUNT || !keys || !values ||
        keys[Q] != FX_Z63_PC_KEY_EFF_QUALITY || keys[STAR] != FX_Z63_PC_KEY_EFF_STAR ||
        keys[PICK_STAR] != FX_Z63_PC_KEY_STAR || keys[TYPE] != FX_Z63_PC_KEY_QUALITY ||
        keys[TIER] != FX_Z63_PC_KEY_JPEG_TIER || values[Q] > 7u || values[STAR] > 1u ||
        values[PICK_STAR] > 1u)
        return ok;
    const uint32_t release = pc_picker_release();
    if (!release || !fx_z63_pc_stock_hsfc()) return ok;
    /* The picker reflects the saved choice. Live view must not promise RAW
     * during a C120 dial change before the matching CONFIGURE succeeds. */
    if (values[TYPE] <= FX_Z63_RAW_PRECAPTURE_FRAME_RAW &&
        release == PC_RELEASE_C120) {
        const uint32_t plan = pc_authorized();
        if (plan != release && plan != PC_C120_STANDBY) return ok;
    }
    const uint32_t quality = pc_display_quality(values[TYPE], values[TIER]);
    if (quality != UINT32_MAX) {
        values[Q] = quality;
        values[STAR] = values[PICK_STAR];
    }
    return ok;
}

static void fill_snapshot(FxZ63RawPrecaptureInputs *inputs)
{
    inputs->control_on = video_feature_on(Z63_FEATURE_RAW_PRECAPTURE) ? 1u : 0u;
    inputs->hdr_mode = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_HDR);
    inputs->raw_lossless = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_RAW_LOSSLESS);
    inputs->release = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_RELEASE);
    inputs->quality = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_QUALITY);
    inputs->compression = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    inputs->jpeg_tier = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_JPEG_TIER);
    inputs->star = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_STAR);
}

static void pc_revoke(int detach)
{
    const uint64_t clear = UINT32_MAX | (detach ? PC_UI_ATTACHED : 0u);
    uint64_t old = pc_state();
    while (!atomic_compare_exchange_weak_explicit(&s_pc_plan_release, &old,
               (old & ~clear) + PC_GENERATION, memory_order_acq_rel, memory_order_acquire)) {}
    if ((uint32_t)old) fx_z63_pc_note_clear(1u);
}

FxResult fx_z63_raw_pc_clear(void)
{
    pc_revoke(0);
    return FX_OK;
}

void fx_z63_pc_diag(uint32_t *plan_valid, uint32_t *frame_mode, uint32_t *mark_calls)
{
    const uint32_t rel = fxi_pc_plan_release();
    const uint32_t pv = rel && rel == fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_RELEASE);
    uint32_t fm = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    if (pv) {
        const uint32_t q = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_QUALITY);
        const uint32_t comp = fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_COMPRESSION);
        if (fxi_pc_he_release(rel, comp) &&
            (q == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG ||
             q == FX_Z63_RAW_PRECAPTURE_FRAME_RAW))
            fm = q;
    }
    if (plan_valid) *plan_valid = pv;
    if (frame_mode) *frame_mode = fm;
    if (mark_calls) *mark_calls = atomic_load_explicit(&s_pc_mark_calls, memory_order_relaxed);
}

void fx_z63_pc_diag_ex(uint32_t out[9])
{
    if (!out) return;
    out[0] = atomic_load_explicit(&s_pc_admit_calls, memory_order_relaxed);
    out[1] = atomic_load_explicit(&s_pc_admit_fail_why, memory_order_acquire);
    out[2] = atomic_load_explicit(&s_pc_last_rel, memory_order_relaxed);
    out[3] = atomic_load_explicit(&s_pc_last_qual, memory_order_relaxed);
    out[4] = atomic_load_explicit(&s_pc_last_comp, memory_order_relaxed);
    out[5] = atomic_load_explicit(&s_pc_mode_not_jpeg, memory_order_relaxed);
    out[6] = atomic_load_explicit(&s_pc_mark_no_raw, memory_order_relaxed);
    out[7] = atomic_load_explicit(&s_pc_plan_clear_count, memory_order_relaxed);
    out[8] = atomic_load_explicit(&s_pc_plan_clear_why, memory_order_acquire);
}

void fx_z63_pc_strip_diag(uint32_t out[4])
{
    if (!out) return;
    out[0] = atomic_load_explicit(&s_pc_strip_dims, memory_order_relaxed);
    out[1] = atomic_load_explicit(&s_pc_strip_raw48, memory_order_relaxed);
    out[2] = atomic_load_explicit(&s_pc_strip_pay_lo, memory_order_relaxed);
    out[3] = atomic_load_explicit(&s_pc_strip_pay_hi, memory_order_relaxed);
}

static FxResult pc_op_status(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes) return FX_ARGUMENT;
    FxZ63RawPrecaptureInputs in;
    fill_snapshot(&in);
    const uint32_t stock_hsfc = fxi_pc_stock_hsfc_values(in.hdr_mode, in.raw_lossless, in.release);
    const int active = in.control_on && stock_hsfc && fxi_pc_plan_release() == in.release &&
        fxi_pc_he_release(in.release, in.compression) && in.quality <= FX_Z63_RAW_PRECAPTURE_FRAME_RAW &&
        in.jpeg_tier <= 2u && in.star <= 1u;
    /* Stock HSFC stays on; marked frames temporarily switch M+0x294 to add RAW. */
    const uint32_t hsfc = stock_hsfc;
    FxZ63RawPrecaptureStatus status = {
        .allowed = (uint32_t)active,
        .release = in.release,
        .quality = in.quality,
        .compression = in.compression,
        .frame_mode = active ? in.quality : FX_Z63_RAW_PRECAPTURE_FRAME_JPEG,
        .hsfc = hsfc,
        .ring_used = s_ring.used,
        .ring_rejected = s_ring.rejected,
        .admitted = s_ring.admitted,
        .kept = s_ring.kept,
        .published = s_ring.published,
        .refused = s_ring.refused,
        .last_refused = s_ring.last_refused,
    };
    memcpy(a->data, &status, sizeof(status));
    a->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

static FxResult pc_op_configure(const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63RawPrecapturePlan))
        return FX_ARGUMENT;
    FxZ63RawPrecapturePlan plan;
    memcpy(&plan, q->data, sizeof(plan));
    if (plan.reserved ||
        plan.valid > 1u || plan.control_on > 1u ||
        plan.combo_enabled > 1u || plan.display_valid > 1u ||
        plan.selected > 1u ||
        (plan.selected_mode != FX_Z63_RAW_PRECAPTURE_FRAME_RAW &&
         plan.selected_mode != FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG &&
         plan.selected_mode != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG))
        return FX_ARGUMENT;
    if (!plan.valid) return fx_z63_raw_pc_clear();
    /* C120 JPEG standby confirms only the release. Neither a RAW selection
     * nor a file is implied. The same gate, routes and live inputs are mandatory. */
    const uint32_t selected = plan.quality != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    if (!plan.control_on || plan.combo_enabled != selected || plan.selected != selected ||
        plan.quality != plan.selected_mode || (!selected && plan.release != PC_RELEASE_C120) ||
        !fxi_pc_he_release(plan.release, plan.compression) || plan.jpeg_tier > 2u || plan.star > 1u ||
        !fxi_pc_stock_hsfc_values(plan.hdr_mode, plan.raw_lossless, plan.release) ||
        plan.hsfc_result != 1u || plan.status_hsfc != 1u ||
        plan.status_frame_mode != plan.quality)
        return FX_ARGUMENT;
    uint64_t state = pc_state();
    if (!video_feature_on(Z63_FEATURE_RAW_PRECAPTURE)) return FX_INTERRUPTED;
    if (!selected && !(state & PC_UI_ATTACHED)) return FX_STATE;
    if (fx_z63_raw_pc_routes_check(0) != FW_ROUTE_READY) {
        (void)fx_z63_raw_pc_clear();
        return FX_CAPABILITY;
    }
    FxZ63RawPrecaptureInputs in;
    fill_snapshot(&in);
    if (fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE ||
        !in.control_on || in.release != plan.release || in.quality != plan.quality ||
        in.compression != plan.compression || in.hdr_mode != plan.hdr_mode ||
        in.raw_lossless != plan.raw_lossless || in.jpeg_tier != plan.jpeg_tier || in.star != plan.star) {
        (void)fx_z63_raw_pc_clear();
        return FX_BUSY;
    }
    const uint64_t next = (state & ~UINT64_C(0xffffffff)) |
                          (selected ? plan.release : PC_C120_STANDBY);
    return atomic_compare_exchange_strong_explicit(&s_pc_plan_release, &state, next,
               memory_order_acq_rel, memory_order_acquire) ? FX_OK : FX_INTERRUPTED;
}

static FxResult raw_pc_call(FxPlatformOwner *owner, uint32_t op,
                            const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    if (op != FX_Z63_RAW_PRECAPTURE_CONFIGURE && !video_feature_on(Z63_FEATURE_RAW_PRECAPTURE))
        return FX_INTERRUPTED;
    if (op == FX_Z63_RAW_PRECAPTURE_STATUS)
        return pc_op_status(q, a);
    if (op == FX_Z63_RAW_PRECAPTURE_SNAPSHOT) {
        if (q->bytes) return FX_ARGUMENT;
        uint64_t state = pc_state();
        FxZ63RawPrecaptureInputs in;
        fill_snapshot(&in);
        if (!in.control_on || !atomic_compare_exchange_strong_explicit(&s_pc_plan_release,
                &state, state | PC_UI_ATTACHED, memory_order_acq_rel, memory_order_acquire))
            return FX_INTERRUPTED;
        /* Let the WLM refresh standby after an OFF/ON between two polls. */
        a->value[0] = pc_authorized() == PC_C120_STANDBY;
        memcpy(a->data, &in, sizeof(in));
        a->bytes = (uint32_t)sizeof(in);
        return FX_OK;
    }
    if (op == FX_Z63_RAW_PRECAPTURE_CONFIGURE)
        return pc_op_configure(q);
    return FX_ARGUMENT;
}

static void raw_pc_stop(void)
{
    pc_revoke(1);
}

const FxZ63ModuleService fx_z63_raw_precapture_service = {
    .call = raw_pc_call,
    .stop = raw_pc_stop,
};

#include "raw_precapture_burst.h"
