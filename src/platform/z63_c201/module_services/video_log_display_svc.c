/* camera.video.log_display v2 PIE-safe module service for Nikon Z6III C2.01.
 * Ported from origin/dev-all-features-20261224 (log_display.c and the
 * camera.video.log_display section of sdk_services/z63_video_color.c). */
#include "services.h"
#include "firmware.h"
#include "video_color_addrs.h"
#include "port_video_color.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#if defined(__aarch64__) && defined(FX_FREESTANDING)
extern uint64_t fx_z63_log_display_stock_label(const char *s, uint32_t slot, uint32_t group);
#else
extern uint64_t fx_z63_log_display_stock_label(const char *s, uint32_t slot, uint32_t group);
#endif

static _Atomic uint32_t s_lock;
static FxZ63LogDisplayConfig s_staged;
static FxZ63LogDisplayConfig s_active;
static uint32_t s_staged_valid;
static _Atomic uint32_t s_active_valid;
static _Atomic uint32_t s_generation = 1u;

static const struct { uint64_t at; uint32_t stock; } k_log_display_sites[] = {
    {Z63_VC_LOG_DISP_LABEL0_SITE, Z63_VC_LOG_DISP_LABEL0_STOCK},
    {Z63_VC_LOG_DISP_LABEL1_SITE, Z63_VC_LOG_DISP_LABEL1_STOCK},
};

static int lock_acquire(void)
{
    uint32_t idle = 0u;
    return atomic_compare_exchange_strong_explicit(
        &s_lock, &idle, 1u, memory_order_acquire, memory_order_relaxed);
}

static void lock_release(void)
{
    atomic_store_explicit(&s_lock, 0u, memory_order_release);
}

static int has_nul(const uint8_t *data, uint32_t bytes)
{
    for (uint32_t i = 0u; i < bytes; ++i) {
        if (data[i] == 0u)
            return 1;
    }
    return 0;
}

static void clear_locked(uint32_t bump_generation)
{
    if (bump_generation &&
        atomic_load_explicit(&s_generation, memory_order_acquire) != UINT32_MAX) {
        atomic_fetch_add_explicit(&s_generation, 1u, memory_order_release);
    }
    atomic_store_explicit(&s_active_valid, 0u, memory_order_release);
    s_staged_valid = 0u;
}

uint32_t fx_z63_log_display_routes_check(int32_t *detail)
{
    for (uint32_t i = 0u; i < (uint32_t)(sizeof k_log_display_sites / sizeof *k_log_display_sites); ++i) {
        const uint32_t r = fw_route(k_log_display_sites[i].at, k_log_display_sites[i].stock);
        if (r == FW_ROUTE_READY)
            continue;
        if (detail)
            *detail = (int32_t)i + 1;
        return r;
    }
    if (detail)
        *detail = 0;
    return FW_ROUTE_READY;
}

const FxZ63LogDisplayConfig *fx_z63_log_display_config(uint32_t *generation)
{
    if (generation)
        *generation = atomic_load_explicit(&s_generation, memory_order_acquire);
    if (!fx_z63_service_master_allowed())
        return 0;
    return atomic_load_explicit(&s_active_valid, memory_order_acquire) ? &s_active : 0;
}

uint64_t fx_z63_log_display_label(const char *s, uint32_t slot, uint32_t group)
{
    if (group == 70u && (slot == 2u || slot == 3u) && s &&
        s[0] == 'N' && s[1] == '-' && s[2] == 'L' &&
        s[3] == 'o' && s[4] == 'g' && !s[5]) {
        uint32_t gen = 0u;
        const FxZ63LogDisplayConfig *cfg = fx_z63_log_display_config(&gen);
        if (cfg && cfg->selected && cfg->selected <= FX_Z63_LOG_CURVE_LOG3G10)
            s = (const char *)cfg->label[slot == 2u ? 0u : 1u];
    }
    return fx_z63_log_display_stock_label(s, slot, group);
}

static FxResult log_display_call(FxPlatformOwner *owner, uint32_t op,
                                 const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a)
        return FX_ARGUMENT;
    if (op > FX_Z63_VIDEO_LOG_DISPLAY_STATUS || op == 1u)
        return FX_ARGUMENT;
    if (!lock_acquire())
        return FX_BUSY;

    FxResult result = FX_OK;
    a->bytes = 0u;

    if (op == FX_Z63_VIDEO_LOG_DISPLAY_STATUS) {
        if (q->bytes) {
            result = FX_ARGUMENT;
            goto done;
        }
        FxZ63LogDisplayStatus status;
        status.generation = atomic_load_explicit(&s_generation, memory_order_acquire);
        status.flags = (atomic_load_explicit(&s_active_valid, memory_order_acquire) ? 1u : 0u) |
                       (s_staged_valid ? 2u : 0u);
        memcpy(a->data, &status, sizeof(status));
        a->bytes = (uint32_t)sizeof(status);
        goto done;
    }

    if (!fx_z63_service_master_allowed()) {
        result = FX_INTERRUPTED;
        goto done;
    }

    if (op == FX_Z63_VIDEO_LOG_DISPLAY_CONFIG) {
        if (q->bytes != (uint32_t)sizeof(FxZ63LogDisplayConfig)) {
            result = FX_ARGUMENT;
            goto done;
        }
        FxZ63LogDisplayConfig cfg;
        memcpy(&cfg, q->data, sizeof(cfg));
        if (cfg.retired || cfg.flags || cfg.reserved ||
            cfg.selected > FX_Z63_LOG_CURVE_LOG3G10 ||
            !has_nul(cfg.label[0], FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES) ||
            !has_nul(cfg.label[1], FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES)) {
            result = FX_ARGUMENT;
            goto done;
        }
        s_staged = cfg;
        s_staged_valid = 1u;
    } else if (op == FX_Z63_VIDEO_LOG_DISPLAY_COMMIT) {
        if (q->bytes) {
            result = FX_ARGUMENT;
            goto done;
        }
        if (!s_staged_valid) {
            result = FX_STATE;
            goto done;
        }
        uint32_t gen = atomic_load_explicit(&s_generation, memory_order_acquire);
        if (gen == UINT32_MAX) {
            result = FX_BUDGET;
            goto done;
        }
        ++gen;
        s_active = s_staged;
        s_staged_valid = 0u;
        atomic_store_explicit(&s_generation, gen, memory_order_release);
        atomic_store_explicit(&s_active_valid, 1u, memory_order_release);
        a->value[0] = gen;
    } else {
        /* FX_Z63_VIDEO_LOG_DISPLAY_CLEAR */
        if (q->bytes) {
            result = FX_ARGUMENT;
            goto done;
        }
        clear_locked(1u);
        a->value[0] = atomic_load_explicit(&s_generation, memory_order_acquire);
    }

done:
    lock_release();
    return result;
}

static void log_display_stop(void)
{
    if (!lock_acquire())
        return;
    clear_locked(1u);
    lock_release();
}

void fx_z63_log_display_reset(void)
{
    atomic_store_explicit(&s_lock, 0u, memory_order_release);
    memset(&s_staged, 0, sizeof(s_staged));
    memset(&s_active, 0, sizeof(s_active));
    s_staged_valid = 0u;
    atomic_store_explicit(&s_active_valid, 0u, memory_order_release);
    atomic_store_explicit(&s_generation, 1u, memory_order_release);
}

const FxZ63ModuleService fx_z63_video_log_display_service = {
    .call = log_display_call,
    .stop = log_display_stop,
};
