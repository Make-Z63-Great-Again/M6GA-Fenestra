/* camera.photo.tools v2 service op handlers and state transitions. */
#include "photo_tools_internal.h"
#include "photo_ready.h"
#if defined(FX_CARD_PORT_INPUTS) && defined(FX_FREESTANDING)
#include "../native_menus/photo_native_pages.h"
#endif
#include "../../common/port_media.h"

/* SDR and HLG are the only valid tones. Save the original + 1 until restored. */
static _Atomic uint32_t tone_before;

int pt_i_stock_area_valid(uint32_t area)
{
    return area == FX_Z63_PHOTO_TOOLS_AREA_FX || area == FX_Z63_PHOTO_TOOLS_AREA_DX ||
           area == FX_Z63_PHOTO_TOOLS_AREA_16_9 || area == FX_Z63_PHOTO_TOOLS_AREA_1_1;
}

int pt_i_routeb_area_valid(uint32_t area)
{
    return area == FX_Z63_PHOTO_TOOLS_AREA_239 || area == FX_Z63_PHOTO_TOOLS_AREA_6524;
}

static int pt_take(void)
{
    for (uint32_t spin = 0u; spin < 64u; ++spin) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_weak_explicit(
                &fx_z63_pt_state.lock, &expected, 1u,
                memory_order_acquire, memory_order_relaxed))
            return 1;
    }
    return 0;
}

static void pt_give(void)
{
    atomic_store_explicit(&fx_z63_pt_state.lock, 0u, memory_order_release);
}

/* Report and geometry are separate SDK operations. A staged selection is
 * not active until the matching REPORT is committed under the same lock. */
int pt_i_active_crop(FxZ63PhotoToolsRouteB *out)
{
    if (!fx_z63_pt_state.selected_custom || !pt_take()) return 0;
    const int active = fx_z63_pt_state.routeb_valid && fx_z63_pt_state.report_valid &&
        fx_z63_pt_state.selected_custom == fx_z63_pt_state.routeb.selector &&
        (fx_z63_pt_state.report.flags & FX_Z63_PT_R_ROUTEB_ACTIVE) != 0u;
    if (active) *out = fx_z63_pt_state.routeb;
    pt_give();
    return active;
}

static void pt_xmp_clear(void)
{
    atomic_store_explicit(&fx_z63_pt_state.xmp_committed, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.xmp_received, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.xmp_total, 0u, memory_order_release);
}

static void pt_arm_reset_locked(void)
{
    atomic_store_explicit(&fx_z63_pt_state.sdr_arm, 0u, memory_order_release);
    fx_z63_pt_state.sdr_paused = 0u;
    atomic_store_explicit(&fx_z63_pt_state.raw_uncropped, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.selected_custom, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_stage, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_failed_stage, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_rollback, 1u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_x, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_y, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_w, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_h, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.image_area, FX_Z63_PHOTO_TOOLS_AREA_FX, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.report_valid, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.routeb_valid, 0u, memory_order_release);
    pt_xmp_clear();
}

void pt_i_revoke_wide(void)
{
    atomic_store_explicit(&fx_z63_pt_state.selected_custom, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_stage, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_x, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_y, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_w, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_h, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_rollback, 1u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.report_valid, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.routeb_valid, 0u, memory_order_release);
    pt_xmp_clear();
}

/* The selected area can still be FX when a DX lens overrides it. */
int pt_i_full_fx(void)
{
    return pt_i_setting_get(Z63_PT_KEY_IMAGE_AREA) == FX_Z63_PHOTO_TOOLS_AREA_FX &&
           pt_i_setting_get(Z63_PT_KEY_EFFECTIVE_AREA) == FX_Z63_PHOTO_TOOLS_AREA_FX;
}

static uint32_t pt_stock_area(void)
{
    const uint32_t area = pt_i_setting_get(Z63_PT_KEY_IMAGE_AREA);
    return pt_i_stock_area_valid(area) ? area : FX_Z63_PHOTO_TOOLS_AREA_FX;
}

static FxResult pt_write_area(uint32_t area)
{
    if (!pt_i_stock_area_valid(area))
        return FX_CAPABILITY;
    if (!fx_z63_photo_tools_menu_preimage_ok())
        return FX_INTEGRITY;
    const uint32_t current = pt_i_setting_get(Z63_PT_KEY_IMAGE_AREA);
    if (current == area)
        return FX_OK;
    if ((pt_i_setting_set(Z63_PT_KEY_IMAGE_AREA, area) & 1u) != 0u &&
        pt_i_setting_get(Z63_PT_KEY_IMAGE_AREA) == area)
        return FX_OK;
    if (pt_i_stock_area_valid(current))
        (void)pt_i_setting_set(Z63_PT_KEY_IMAGE_AREA, current);
    return FX_INTEGRITY;
}

static FxResult pt_write_tone(uint32_t mode)
{
    if (mode > 1u)
        return FX_ARGUMENT;
    if (!fx_z63_photo_tools_menu_preimage_ok())
        return FX_INTEGRITY;
    const uint32_t current = pt_i_setting_get(Z63_PT_KEY_TONE_MODE);
    atomic_store_explicit(&fx_z63_pt_state.diag_last_tone_readback, current, memory_order_relaxed);
    if (current > 1u) {
        tone_before = 0u;
        return FX_INTEGRITY;
    }
    if (tone_before == current + 1u)
        tone_before = 0u;
    if (current == mode)
        return FX_OK;
    const uint32_t ok = pt_i_setting_set(Z63_PT_KEY_TONE_MODE, mode) & 1u;
    atomic_store_explicit(&fx_z63_pt_state.diag_last_tone_set, ok, memory_order_relaxed);
    uint32_t rb = pt_i_setting_get(Z63_PT_KEY_TONE_MODE);
    const int confirmed = ok && rb == mode;
    if (!confirmed && rb != current) {
        (void)pt_i_setting_set(Z63_PT_KEY_TONE_MODE, current);
        rb = pt_i_setting_get(Z63_PT_KEY_TONE_MODE);
    }
    /* Even a failed setter may have changed the key. Keep the original for
     * RESTORE if the immediate rollback did not take effect. */
    if (rb == mode) tone_before = tone_before == mode + 1u ? 0u : current + 1u;
    atomic_store_explicit(&fx_z63_pt_state.diag_last_tone_readback, rb, memory_order_relaxed);
    return confirmed ? FX_OK : FX_INTEGRITY;
}

static FxResult pt_restore_tone(int deferred)
{
    if (!pt_take()) return FX_BUSY;
    if (deferred && !fx_z63_pt_state.stop_pending) {
        pt_give();
        return FX_OK;
    }
    pt_arm_reset_locked();
    const uint32_t saved = tone_before;
    FxResult rc = FX_OK;
    if (saved) {
        if (!fx_z63_app_ready() || fx_port_media_removed() || fx_card_port_boot_aborted())
            rc = FX_INTERRUPTED;
        else if (fx_z63_photo_tools_record_busy()) rc = FX_BUSY;
        else rc = pt_write_tone(saved - 1u);
    }
    if (rc != FX_BUSY) {
        if (deferred) tone_before = 0u;
        fx_z63_pt_state.stop_pending = 0u;
    }
    pt_give();
    return rc;
}

void fx_z63_photo_tools_tick(void)
{
    if (fx_z63_pt_state.stop_pending) (void)pt_restore_tone(1);
}

/* --- Service op handlers --- */

static FxResult pt_op_status(FxServiceReply *reply)
{
    if (!fx_z63_app_ready()) return FX_BUSY;
    FxZ63PhotoToolsStatus st;
    uint32_t flags = FX_Z63_PT_F_BOOTED | FX_Z63_PT_F_SDR_ULTRA | FX_Z63_PT_F_SDR_BURST;
    if (fx_z63_photo_tools_admitted()) flags |= FX_Z63_PT_F_ADMITTED;
    if (fx_z63_photo_tools_menu_preimage_ok()) flags |= FX_Z63_PT_F_PREIMAGE;
    if (fx_z63_photo_tools_sdr_wired()) {
        flags |= FX_Z63_PT_F_SDR_WIRED;
        if (fx_z63_photo_tools_sdr_preimage_ok()) flags |= FX_Z63_PT_F_SDR_PREIMAGE;
    }
    if ((flags & FX_Z63_PT_F_PREIMAGE) && fx_z63_photo_tools_routeb_preimage_ok() && pt_i_full_fx())
        flags |= FX_Z63_PT_F_ROUTEB_PREIMAGE | FX_Z63_PT_F_RAW_WIRED;
    st.release_mode = fx_z63_photo_tools_release_mode();
    if (st.release_mode <= 2u) flags |= FX_Z63_PT_F_ORDINARY;
    if (fx_z63_photo_tools_record_busy()) flags |= FX_Z63_PT_F_RECORD_BUSY;
    const uint32_t sdr = FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_PREIMAGE |
                         FX_Z63_PT_F_SDR_WIRED | FX_Z63_PT_F_SDR_PREIMAGE;
    /* Surface even a complete off/on cycle between two worker polls. The WLM
     * must acknowledge the hide before it polls this selector again. */
    if (!atomic_exchange(&fx_z63_pt_state.sdr_revoked, 0u) &&
#if defined(FX_CARD_PORT_INPUTS) && defined(FX_FREESTANDING)
        fx_z63_photo_native_installed() &&
#endif
        (flags & sdr) == sdr && pt_i_sdr_compressed()) flags |= FX_Z63_PT_F_SDR_CONFIRMED;
    if (fx_z63_pt_state.sdr_arm == PT_SDR_FAILED) flags |= FX_Z63_PT_F_SDR_FAILED;
    st.flags = flags;
    st.stock_area = pt_stock_area();
    st.tone_mode = pt_i_setting_get(Z63_PT_KEY_TONE_MODE);
    if (!(flags & FX_Z63_PT_F_SDR_CONFIRMED) || st.tone_mode != 0u) {
        fx_z63_pt_state.sdr_arm = 0u;
        fx_z63_pt_state.sdr_paused = 0u;
    }
    if (st.tone_mode > 1u || tone_before == st.tone_mode + 1u)
        tone_before = 0u;
    st.stock_sdr_heif = 0u;
    st.reserved = 0u;
    memcpy(reply->data, &st, sizeof(st));
    reply->bytes = (uint32_t)sizeof(st);
    return FX_OK;
}

int pt_i_sdr_ultra(void)
{
    uint64_t arm = fx_z63_pt_state.sdr_arm;
    return arm != PT_SDR_FAILED && (arm & PT_SDR_ULTRA) &&
           !fx_z63_pt_state.stop_pending && fx_z63_photo_tools_sdr_shown() == 1 &&
           fx_z63_pt_state.sdr_arm == arm;
}

static FxResult pt_publish_sdr(uint32_t flags)
{
    fx_z63_pt_state.sdr_paused = (flags & (FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_SDR_READY)) ==
                                 FX_Z63_PT_R_SDR_HEIF;
    if (flags & FX_Z63_PT_R_SDR_READY) {
        /* Preserve an in-flight sequence on refresh. Change quality and
         * authorization together, never replace a synchronous failure. */
        uint64_t options = (flags & FX_Z63_PT_R_SDR_ULTRA) ? PT_SDR_ULTRA : 0u;
        if (flags & FX_Z63_PT_R_SDR_BURST) options |= PT_SDR_BURST;
        uint64_t arm = atomic_load(&fx_z63_pt_state.sdr_arm);
        if (arm != PT_SDR_FAILED && (!arm || (arm & PT_SDR_OPTIONS) != options) &&
            !atomic_compare_exchange_strong(&fx_z63_pt_state.sdr_arm, &arm, PT_SDR_ARMED | options))
            return FX_INTERRUPTED;
    } else {
        fx_z63_pt_state.sdr_arm = 0u;
    }
    return FX_OK;
}

static FxResult pt_validate_sdr(uint32_t flags)
{
    if ((flags & (FX_Z63_PT_R_SDR_READY | FX_Z63_PT_R_SDR_ULTRA)) &&
        (!(flags & FX_Z63_PT_R_SDR_HEIF) || (flags & FX_Z63_PT_R_RAW_UNCROPPED))) return FX_ARGUMENT;
    if ((flags & FX_Z63_PT_R_SDR_HEIF) &&
        (fx_z63_pt_state.sdr_arm == PT_SDR_FAILED || !fx_z63_photo_tools_sdr_wired() ||
         !fx_z63_photo_tools_menu_preimage_ok() ||
         !fx_z63_photo_tools_sdr_preimage_ok() || !pt_i_sdr_compressed() ||
         pt_i_setting_get(Z63_PT_KEY_TONE_MODE) != 0u)) return FX_CAPABILITY;
    /* A C-mode report must explicitly opt in. A release-mode change
     * between STATUS and REPORT asks the worker for a fresh snapshot. */
    if ((flags & FX_Z63_PT_R_SDR_BURST) && !(flags & FX_Z63_PT_R_SDR_READY))
        return FX_ARGUMENT;
    if (flags & FX_Z63_PT_R_SDR_READY) {
        uint32_t release = fx_z63_photo_tools_release_mode();
        if ((flags & FX_Z63_PT_R_SDR_BURST) ? (release - 3u >= 4u) : (release > 2u))
            return FX_BUSY;
    }
    /* A later click may already be waiting while the worker finishes the
     * previous selection. Never commit that obsolete HEIF report. */
    if ((flags & FX_Z63_PT_R_SDR_HEIF) && (fx_z63_pt_state.sdr_queued || fx_z63_pt_state.sdr_revoked))
        return FX_INTERRUPTED;
    return FX_OK;
}

static FxResult pt_op_report(const FxServiceRequest *q)
{
    if (q->bytes != sizeof(FxZ63PhotoToolsReport))
        return FX_ARGUMENT;
    FxZ63PhotoToolsReport r;
    memcpy(&r, q->data, sizeof(r));
    if (r.sdr_ack != ((r.flags & FX_Z63_PT_R_SDR_HEIF) ? FX_Z63_PT_F_SDR_CONFIRMED : 0u))
        return FX_ARGUMENT;
    const uint32_t allowed_flags = FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_RAW_UNCROPPED |
                                   FX_Z63_PT_R_ROUTEB_ACTIVE | FX_Z63_PT_R_WIDE_DIRTY |
                                   FX_Z63_PT_R_SDR_READY | FX_Z63_PT_R_SDR_ULTRA | FX_Z63_PT_R_SDR_BURST;
    if (r.flags & ~allowed_flags)
        return FX_ARGUMENT;
    if (r.selected_custom != 0u && !pt_i_routeb_area_valid(r.selected_custom))
        return FX_ARGUMENT;
    if (!pt_i_stock_area_valid(r.image_area)) return FX_ARGUMENT;
    if (!fx_z63_photo_tools_admitted()) return FX_CAPABILITY;
    /* Preserve the stock FX NEF and crop only the paired developed picture.
     * A cropped sensor readout can never be expanded by rewriting its tags. */
    if (r.selected_custom || (r.flags & (FX_Z63_PT_R_ROUTEB_ACTIVE | FX_Z63_PT_R_WIDE_DIRTY |
                                         FX_Z63_PT_R_RAW_UNCROPPED))) {
        if (!fx_z63_photo_tools_routeb_preimage_ok() || !fx_z63_photo_tools_menu_preimage_ok() ||
            r.image_area != FX_Z63_PHOTO_TOOLS_AREA_FX || !pt_i_full_fx()) return FX_CAPABILITY;
        if (r.selected_custom || (r.flags & (FX_Z63_PT_R_ROUTEB_ACTIVE | FX_Z63_PT_R_WIDE_DIRTY))) {
            const FxZ63PhotoToolsRouteB *cfg = fx_z63_photo_tools_routeb();
            if (!(r.flags & FX_Z63_PT_R_ROUTEB_ACTIVE) || !r.selected_custom ||
                !cfg || cfg->selector != r.selected_custom) return FX_CAPABILITY;
        }
    }
    FxResult validated = pt_validate_sdr(r.flags);
    if (validated != FX_OK) return validated;
    fx_z63_pt_state.report = r;
    atomic_store_explicit(&fx_z63_pt_state.report_valid, 1u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.raw_uncropped, (r.flags & FX_Z63_PT_R_RAW_UNCROPPED) ? 1u : 0u, memory_order_release);
    FxResult authorized = pt_publish_sdr(r.flags);
    if (authorized != FX_OK) return authorized;
    atomic_store_explicit(&fx_z63_pt_state.image_area, r.image_area, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.selected_custom, r.selected_custom, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_stage, r.wide_stage, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_failed_stage, r.wide_failed_stage, memory_order_release);
    if (!(r.flags & FX_Z63_PT_R_RAW_UNCROPPED) || !pt_i_routeb_area_valid(r.selected_custom))
        pt_xmp_clear();
    return FX_OK;
}

static FxResult pt_op_routeb_config(const FxServiceRequest *q)
{
    if (q->bytes != sizeof(FxZ63PhotoToolsRouteB))
        return FX_ARGUMENT;
    FxZ63PhotoToolsRouteB cfg;
    memcpy(&cfg, q->data, sizeof(cfg));
    if (cfg.selector != 0u && !pt_i_routeb_area_valid(cfg.selector))
        return FX_ARGUMENT;
    if (cfg.selector == 0u) {
        pt_xmp_clear();
        fx_z63_pt_state.selected_custom = 0u;
        fx_z63_pt_state.routeb_valid = 0u;
        return FX_OK;
    }
    const int cinema = cfg.selector == FX_Z63_PHOTO_TOOLS_AREA_239;
    const uint32_t num = cinema ? 239u : 65u, den = cinema ? 100u : 24u;
    const uint32_t height = (FX_Z63_PHOTO_ROI_FX_L_W * den / num) & ~(FX_Z63_PHOTO_ROI_ALIGN - 1u);
    if (cfg.lv_num != num || cfg.lv_den != den || cfg.roi_h != height ||
        cfg.roi_y != (FX_Z63_PHOTO_ROI_FX_L_H - height) / 2u ||
        cfg.roi_x != 0u || cfg.roi_w != FX_Z63_PHOTO_ROI_FX_L_W ||
        cfg.af_x != cfg.roi_x || cfg.af_y != cfg.roi_y ||
        cfg.af_w != cfg.roi_w || cfg.af_h != cfg.roi_h)
        return FX_ARGUMENT;
    if (!fx_z63_photo_tools_admitted() || !fx_z63_photo_tools_routeb_preimage_ok() ||
        !fx_z63_photo_tools_menu_preimage_ok() || fx_z63_photo_tools_record_busy() ||
        fx_z63_photo_tools_release_mode() > 2u ||
        !pt_i_full_fx())
        return FX_CAPABILITY;
    fx_z63_pt_state.selected_custom = 0u;
    pt_xmp_clear();
    fx_z63_pt_state.routeb = cfg;
    atomic_store_explicit(&fx_z63_pt_state.routeb_valid, 1u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_x, cfg.roi_x, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_y, cfg.roi_y, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_w, cfg.roi_w, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_roi_h, cfg.roi_h, memory_order_release);
    return FX_OK;
}

static FxResult pt_op_xmp_chunk(const FxServiceRequest *q)
{
    const uint32_t hdr = (uint32_t)offsetof(FxZ63PhotoToolsXmpChunk, data);
    if (q->bytes <= hdr || q->bytes > sizeof(FxZ63PhotoToolsXmpChunk))
        return FX_ARGUMENT;
    if (!fx_z63_photo_tools_admitted())
        return FX_CAPABILITY;
    FxZ63PhotoToolsXmpChunk chunk;
    memset(&chunk, 0, sizeof(chunk));
    memcpy(&chunk, q->data, q->bytes);
    const uint32_t bytes = q->bytes - hdr;
    const uint32_t received = atomic_load_explicit(&fx_z63_pt_state.xmp_received, memory_order_acquire);
    uint32_t claimed = atomic_load_explicit(&fx_z63_pt_state.xmp_total, memory_order_acquire);
    if (!chunk.total || chunk.total > FX_Z63_PHOTO_TOOLS_XMP_MAX ||
        !bytes || bytes > FX_Z63_PHOTO_TOOLS_XMP_CHUNK)
        return FX_ARGUMENT;
    if (received == 0u && chunk.offset == 0u)
        claimed = chunk.total;
    if (claimed != chunk.total || chunk.offset != received || bytes > chunk.total - received)
        return FX_ARGUMENT;
    memcpy(fx_z63_pt_state.xmp_packet + chunk.offset, chunk.data, bytes);
    atomic_store_explicit(&fx_z63_pt_state.xmp_total, chunk.total, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.xmp_received, chunk.offset + bytes, memory_order_release);
    return FX_OK;
}

static FxResult pt_op_xmp_commit(const FxServiceRequest *q)
{
    const uint32_t hdr = (uint32_t)offsetof(FxZ63PhotoToolsXmpChunk, data);
    if (q->bytes < hdr || q->bytes > sizeof(FxZ63PhotoToolsXmpChunk))
        return FX_ARGUMENT;
    if (!fx_z63_photo_tools_admitted())
        return FX_CAPABILITY;
    FxZ63PhotoToolsXmpChunk req;
    memset(&req, 0, sizeof(req));
    memcpy(&req, q->data, hdr);
    const uint32_t total = atomic_load_explicit(&fx_z63_pt_state.xmp_total, memory_order_acquire);
    const uint32_t received = atomic_load_explicit(&fx_z63_pt_state.xmp_received, memory_order_acquire);
    if (!total || received != total)
        return FX_INTEGRITY;
    if (total < 24u || memcmp(fx_z63_pt_state.xmp_packet, "<?xpacket begin=", 16u) != 0 ||
        fx_z63_pt_state.xmp_packet[total - 1u] != 0u)
        return FX_INTEGRITY;
    atomic_store_explicit(&fx_z63_pt_state.xmp_aspect, req.aspect, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.xmp_committed, 1u, memory_order_release);
    return FX_OK;
}

FxResult pt_i_call(FxPlatformOwner *owner, uint32_t op,
                   const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a)
        return FX_ARGUMENT;
    a->bytes = 0u;
    if (fx_z63_pt_state.stop_pending && op != FX_Z63_PHOTO_TOOLS_RESTORE) {
        fx_z63_photo_tools_tick();
        if (fx_z63_pt_state.stop_pending) return FX_BUSY;
    }
    switch (op) {
    case FX_Z63_PHOTO_TOOLS_STATUS:
        return q->bytes ? FX_ARGUMENT : pt_op_status(a);
    case FX_Z63_PHOTO_TOOLS_WRITE_AREA: {
        if (q->bytes != sizeof(FxZ63PhotoToolsRequest))
            return FX_ARGUMENT;
        FxZ63PhotoToolsRequest req;
        memcpy(&req, q->data, sizeof(req));
        if (req.reserved)
            return FX_ARGUMENT;
        if (!pt_i_stock_area_valid(req.value))
            return FX_CAPABILITY;
        if (!fx_z63_photo_tools_admitted() || fx_z63_photo_tools_record_busy())
            return FX_CAPABILITY;
        pt_xmp_clear();
        return pt_write_area(req.value);
    }
    case FX_Z63_PHOTO_TOOLS_WRITE_TONE: {
        if (q->bytes != sizeof(FxZ63PhotoToolsRequest))
            return FX_ARGUMENT;
        FxZ63PhotoToolsRequest req;
        memcpy(&req, q->data, sizeof(req));
        if (req.reserved || req.value > 1u)
            return FX_ARGUMENT;
        if (!pt_take()) return FX_BUSY;
        /* Both formats request SDR. Only a subsequent verified REPORT may arm HEIF. */
        fx_z63_pt_state.sdr_arm = 0u;
        fx_z63_pt_state.sdr_paused = 0u;
        FxResult rc = FX_CAPABILITY;
        if (fx_z63_pt_state.sdr_queued || fx_z63_pt_state.sdr_revoked)
            rc = FX_INTERRUPTED;
        else if (fx_z63_photo_tools_admitted() && !fx_z63_photo_tools_record_busy() &&
            fx_z63_photo_tools_sdr_wired() && fx_z63_photo_tools_sdr_preimage_ok() &&
            fx_z63_photo_tools_menu_preimage_ok() && pt_i_sdr_compressed())
            rc = pt_write_tone(req.value);
        pt_give();
        return rc;
    }
    case FX_Z63_PHOTO_TOOLS_RESTORE: {
        if (q->bytes)
            return FX_ARGUMENT;
        return pt_restore_tone(0);
    }
    case FX_Z63_PHOTO_TOOLS_REPORT:
    case FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG: {
        if (!pt_take()) return FX_BUSY;
        const FxResult rc = op == FX_Z63_PHOTO_TOOLS_REPORT ? pt_op_report(q) : pt_op_routeb_config(q);
        if (op == FX_Z63_PHOTO_TOOLS_REPORT &&
            (rc != FX_OK || fx_z63_pt_state.sdr_queued || fx_z63_pt_state.sdr_revoked)) {
            fx_z63_pt_state.sdr_arm = 0u; /* Rejection or a click during publication. */
            fx_z63_pt_state.sdr_paused = 0u;
        }
        pt_give();
        return rc;
    }
    case FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP:
        return pt_op_xmp_chunk(q);
    case FX_Z63_PHOTO_TOOLS_XMP_COMMIT:
        return pt_op_xmp_commit(q);
    default:
        return FX_ARGUMENT;
    }
}

void pt_i_stop(void)
{
    /* Revoke admission even if a hook still owns the geometry lock. */
    fx_z63_pt_state.stop_pending = 1u;
    fx_z63_photo_tools_tick();
}
