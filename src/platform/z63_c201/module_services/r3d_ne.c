/* C2.01 understands RAW type 6. Type 7 is only the v1 plugin request. */
#include "r3d_ne_internal.h"
#include "video_color_ready.h"

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static uint32_t stock_video_get(uint32_t key, uint32_t *value)
{
    return ((uint32_t (*)(uint32_t, uint32_t *))(uintptr_t)Z63_R3D_VIDEO_GET)(key, value);
}

static uint32_t stock_video_set(uint32_t key, uint32_t value)
{
    return ((uint32_t (*)(uint32_t, uint32_t))(uintptr_t)Z63_R3D_VIDEO_SET)(key, value);
}

#else
extern uint32_t fx_test_z63_r3d_video_get(uint32_t key, uint32_t *value);
extern uint32_t fx_test_z63_r3d_video_set(uint32_t key, uint32_t value);
#define stock_video_get fx_test_z63_r3d_video_get
#define stock_video_set fx_test_z63_r3d_video_set
#endif

static atomic_flag s_lock = ATOMIC_FLAG_INIT;
static _Atomic uint32_t s_pending, s_choice;
static uint32_t s_revision, s_last_result;
static uint32_t s_owned, s_saved_type, s_owner, s_generation, s_claim;

int fx_z63_r3d_ne_site_intact(uint64_t site, uint32_t stock)
{
    return FW_AT(uint32_t, site) == stock;
}

#ifdef FX_CARD_PORT_INPUTS
#include "installed_route.h"
extern int32_t fx_z63_plugin_card_open(const char *path, uint32_t flags, uint32_t attr);

/* Check the .R3D sibling too, outside the DCF lock, after APP_READY. */
int fxi_r3d_destination_available(const char *name)
{
    if (!fx_z63_app_ready() || fx_port_media_removed()) return 0;
    const int32_t fd = fx_z63_plugin_card_open(name, 0u, 0u);
    if (fd < 0) return !fx_port_media_removed();
    (void)FX_PORT_CLOSE_FILE(fd);
    return 0;
}
#endif

static int matches(uint64_t site, uint32_t stock, uint32_t link)
{
    const uint32_t word = FW_AT(uint32_t, site);
#ifdef FX_CARD_PORT_INPUTS
    return fw_installed_route(site, word, stock, link);
#else
    return word != stock && (word >> 26) == (link ? 0x25u : 5u);
#endif
}

static int routes_ready(void)
{
#ifdef FX_CARD_PORT_INPUTS
    if (!video_recorder_ready()) return 0;
#endif
    return matches(Z63_R3D_PREPARE_SITE, Z63_R3D_PREPARE_STOCK, 0u) &&
           matches(Z63_R3D_DESCRIBE_SITE, Z63_R3D_DESCRIBE_STOCK, 1u) &&
           matches(Z63_R3D_CREATE_SITE, Z63_R3D_CREATE_STOCK, 1u) &&
           matches(Z63_R3D_SPLIT_SITE, Z63_R3D_SPLIT_STOCK, 1u);
}

static int record_busy(void)
{
    return fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE;
}

/* Bit zero selects R3D. A new stock selection also invalidates an in-flight SET. */
int fx_z63_r3d_ne_selected(void)
{
    return (atomic_load_explicit(&s_choice, memory_order_acquire) & 1u) != 0u;
}

void fx_z63_r3d_ne_stock_selected(void)
{
    uint32_t choice = atomic_load_explicit(&s_choice, memory_order_relaxed);
    while (!atomic_compare_exchange_weak_explicit(&s_choice, &choice, (choice | 1u) + 1u,
                                                   memory_order_release, memory_order_relaxed)) {}
}

int fx_z63_r3d_ne_state(void)
{
    if (!routes_ready()) return FX_Z63_R3D_FOREIGN;
    return fx_z63_r3d_ne_selected() ? FX_Z63_R3D_ARMED : FX_Z63_R3D_STOCK;
}

static FxResult r3d_reply(FxServiceReply *reply)
{
    uint32_t type;
    if (stock_video_get(Z63_R3D_FILE_TYPE_KEY, &type) != 1u) return FX_IO;
    const int busy = record_busy();
    if (!busy && type != FX_Z63_R3D_NE_FILE_TYPE_NRAW && fx_z63_r3d_ne_selected())
        fx_z63_r3d_ne_stock_selected();
    const int state = fx_z63_r3d_ne_state();
    const FxZ63R3dNeStatus status = {
        .revision = s_revision,
        .state = (uint32_t)state,
        .enabled = state == FX_Z63_R3D_ARMED && type == FX_Z63_R3D_NE_FILE_TYPE_NRAW,
        .mode_id = type,
        .last_result = s_last_result,
        .flags = (busy ? FX_Z63_R3D_NE_FLAG_BUSY : 0u) |
                 (fx_z63_app_ready() && state >= 0 ? FX_Z63_R3D_NE_FLAG_READY : 0u),
    };
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

static int owns_selector(void)
{
    return (atomic_load_explicit(&s_choice, memory_order_acquire) | 1u) == s_claim;
}

static FxResult r3d_clear(void)
{
    if (s_owned) {
        atomic_store_explicit(&s_pending, 1u, memory_order_release);
        if (record_busy()) return FX_BUSY;
        if (owns_selector() && s_saved_type != FX_Z63_R3D_NE_FILE_TYPE_NRAW) {
            uint32_t current;
            if (stock_video_get(Z63_R3D_FILE_TYPE_KEY, &current) != 1u) return FX_IO;
            if (current == FX_Z63_R3D_NE_FILE_TYPE_NRAW && owns_selector()) {
                if (record_busy()) return FX_BUSY;
                if (stock_video_set(Z63_R3D_FILE_TYPE_KEY, s_saved_type) != 1u ||
                    stock_video_get(Z63_R3D_FILE_TYPE_KEY, &current) != 1u || current != s_saved_type)
                    return FX_IO;
            }
        }
        fx_z63_r3d_ne_stock_selected();
        s_owned = 0u;
        ++s_revision;
    }
    atomic_store_explicit(&s_pending, 0u, memory_order_release);
    return FX_OK;
}

static FxResult r3d_enable(const FxPlatformOwner *owner)
{
    if (!fx_z63_app_ready()) return FX_INTERRUPTED;
    if (record_busy() || atomic_load_explicit(&s_pending, memory_order_acquire)) return FX_BUSY;
    if (!routes_ready()) return FX_CAPABILITY;
    uint32_t choice = atomic_load_explicit(&s_choice, memory_order_acquire);
    uint32_t type, observed;
    if (stock_video_get(Z63_R3D_FILE_TYPE_KEY, &type) != 1u) return FX_IO;
    if (type > FX_Z63_R3D_NE_FILE_TYPE_NRAW) return FX_STATE;
    if ((choice & 1u) && type == FX_Z63_R3D_NE_FILE_TYPE_NRAW) return FX_OK;
    if (record_busy()) return FX_BUSY;
    s_claim = choice | 1u;
    s_saved_type = type;
    s_owned = 1u;
    s_owner = owner->owner;
    s_generation = owner->generation;
    const int accepted = type == FX_Z63_R3D_NE_FILE_TYPE_NRAW ||
                         stock_video_set(Z63_R3D_FILE_TYPE_KEY, FX_Z63_R3D_NE_FILE_TYPE_NRAW) == 1u;
    const int confirmed = accepted && stock_video_get(Z63_R3D_FILE_TYPE_KEY, &observed) == 1u &&
                          observed == FX_Z63_R3D_NE_FILE_TYPE_NRAW;
    if (!confirmed || record_busy()) {
        (void)r3d_clear();
        return confirmed ? FX_BUSY : FX_IO;
    }
    if (!atomic_compare_exchange_strong_explicit(&s_choice, &choice, s_claim,
                                                  memory_order_release, memory_order_relaxed)) {
        (void)r3d_clear();
        return FX_STALE;
    }
    ++s_revision;
    return FX_OK;
}

static FxResult r3d_command(const FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q)
{
    if (s_owned && (owner->owner != s_owner || owner->generation != s_generation))
        return FX_BUSY;
    if (op == FX_Z63_R3D_NE_CLEAR)
        return q->bytes ? FX_ARGUMENT : r3d_clear();
    FxZ63R3dNeSet set;
    if (op != FX_Z63_R3D_NE_SET || q->bytes != sizeof(set)) return FX_ARGUMENT;
    memcpy(&set, q->data, sizeof(set));
    if (set.enabled != 1u || set.mode_selector != FX_Z63_R3D_NE_FILE_TYPE_NEV || set.flags)
        return FX_ARGUMENT;
    if (set.expected_revision != s_revision) return FX_STALE;
    return r3d_enable(owner);
}

static FxResult r3d_call(FxPlatformOwner *owner, uint32_t op,
                         const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !q || !a) return FX_ARGUMENT;
    a->bytes = 0u;
    if (atomic_flag_test_and_set_explicit(&s_lock, memory_order_acquire)) return FX_BUSY;
    FxResult r = FX_OK;
    if (op == FX_Z63_R3D_NE_STATUS) {
        if (q->bytes) r = FX_ARGUMENT;
    } else {
        r = r3d_command(owner, op, q);
        s_last_result = (uint32_t)r;
    }
    if (r == FX_OK) r = r3d_reply(a);
    atomic_flag_clear_explicit(&s_lock, memory_order_release);
    return r;
}

void fx_z63_r3d_ne_tick(void)
{
    if (!atomic_load_explicit(&s_pending, memory_order_acquire) ||
        atomic_flag_test_and_set_explicit(&s_lock, memory_order_acquire)) return;
    if (atomic_load_explicit(&s_pending, memory_order_acquire))
        s_last_result = (uint32_t)r3d_clear();
    atomic_flag_clear_explicit(&s_lock, memory_order_release);
}

static void r3d_stop(void)
{
    atomic_store_explicit(&s_pending, 1u, memory_order_release);
    fx_z63_r3d_ne_tick();
}

const FxZ63ModuleService fx_z63_r3d_ne_service = {
    .call = r3d_call,
    .stop = r3d_stop,
};
