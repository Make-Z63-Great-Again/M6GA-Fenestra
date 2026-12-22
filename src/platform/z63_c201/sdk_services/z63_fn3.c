#include "z63_fn3.h"

#include "../fenestra_gate.h"
#include "../fn3.h"
#include "../port.h"
#include "../save_diag.h"
#include "../storage_paths.h"
#include "../../../card_boot_native.h"
#include "fenestra_memory.h"
#include "z63_callbacks.h"

#define FN3_CFG_PATH FX_Z63_CONFIG_DIR "\\FN3.CFG"
#define FN3_WORD_READ_LIMIT 128u
#define FN3_CODE_LIMIT 0x43000000ULL
#define FN3_WORD_LIMIT 0xA40000000ULL

/* Every address the service may change is fixed at build time from the stock
 * image: the plugin chooses when, the Port decides where and what. */
typedef struct { uint32_t va, stock, target; } FxZ63Fn3Site;
#include "fn3_sites.h"
#define FN3_COUNT(a) ((uint32_t)(sizeof(a) / sizeof((a)[0])))

extern int fx_card_port_boot_aborted(void);

static FxZ63SaveDiag s_fn3_save_diag;
static _Atomic uint32_t s_fn3_boot_pending;

const FxZ63SaveDiag *fx_z63_fn3_save_diag(void)
{
    return &s_fn3_save_diag;
}

static int fn3_allowed(const FxZ63PortState *port)
{
    if (!port)
        return 0;
    if (!atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    return atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire) != 0u;
}

void fx_z63_fn3_boot(FxZ63PortState *port)
{
    if (!port || !fn3_allowed(port))
        return;
    if (!fx_z63_callback_attached(FX_Z63_CB_FN3)) {
        atomic_store_explicit(&s_fn3_boot_pending, 1u, memory_order_release);
        return;
    }
    FxResult rc = fx_z63_callback_call(FX_Z63_CB_FN3, FX_Z63_CB_FN3_BOOT,
                                        0u, 0u, 3000u);
    if (rc == FX_CAPABILITY)
        atomic_store_explicit(&s_fn3_boot_pending, 1u, memory_order_release);
    else
        atomic_store_explicit(&s_fn3_boot_pending, 0u, memory_order_release);
}

void fx_z63_fn3_boot_if_attached(FxZ63PortState *port)
{
    if (!port || !atomic_load_explicit(&s_fn3_boot_pending, memory_order_acquire))
        return;
    if (!fn3_allowed(port) || !fx_z63_callback_attached(FX_Z63_CB_FN3))
        return;
    /* fx_z63_callback_post returns > 0 sequence on enqueue, < 0 FxResult on error. */
    if (fx_z63_callback_post(FX_Z63_CB_FN3, FX_Z63_CB_FN3_BOOT, 0u, 0u) > 0)
        atomic_store_explicit(&s_fn3_boot_pending, 0u, memory_order_release);
}

#if defined(__aarch64__)
extern const uint8_t fx_z63_fn3_report[] __attribute__((visibility("hidden")));
extern const uint8_t fx_z63_fn3_report_end[] __attribute__((visibility("hidden")));
#endif

static uint32_t report_size(void)
{
#if defined(__aarch64__)
    return (uint32_t)(fx_z63_fn3_report_end - fx_z63_fn3_report);
#else
    return 0u;
#endif
}

static int read_address_ok(uint64_t va, uint32_t bytes)
{
    return (va & 3ULL) == 0ULL && bytes && bytes <= 512u &&
        va >= UINT64_C(0x40000000) && va <= FN3_WORD_LIMIT &&
        (uint64_t)bytes <= FN3_WORD_LIMIT - va;
}

static int store_word_ok(uint64_t va, uint32_t value)
{
    for (uint32_t i = 0u; i < FN3_COUNT(fn3_page_words); ++i)
        if (fn3_page_words[i].va == va)
            return value == fn3_page_words[i].stock || value == fn3_page_words[i].target;
    return 0;
}

static int code_range_ok(uint64_t va, uint32_t bytes)
{
    for (uint32_t i = 0u; i < FN3_COUNT(fn3_blobs); ++i)
        if (va >= fn3_blobs[i].va && bytes <= fn3_blobs[i].bytes &&
            va - fn3_blobs[i].va <= fn3_blobs[i].bytes - bytes)
            return 1;
    return 0;
}

static int patch_ok(const FxZ63Fn3Patch *patch)
{
    for (uint32_t i = 0u; i < FN3_COUNT(fn3_sites); ++i) {
        const FxZ63Fn3Site *site = &fn3_sites[i];
        if (site->va == patch->va)
            return (patch->expected == site->stock && patch->target == site->target) ||
                (patch->expected == site->target && patch->target == site->stock);
    }
    return 0;
}

static FxResult read_words(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Range))
        return FX_ARGUMENT;
    FxZ63Fn3Range request;
    memcpy(&request, q->data, sizeof(request));
    if (request.reserved || !request.count || request.count > FN3_WORD_READ_LIMIT ||
        !read_address_ok(request.va, request.count * 4u))
        return FX_ARGUMENT;
    for (uint32_t i = 0u; i < request.count; ++i) {
        uint32_t word = *(const volatile uint32_t *)(uintptr_t)
            (request.va + (uint64_t)i * 4ULL);
        memcpy(a->data + i * 4u, &word, 4u);
    }
    a->bytes = request.count * 4u;
    return FX_OK;
}

static FxResult code_writable(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Range))
        return FX_ARGUMENT;
    FxZ63Fn3Range request;
    memcpy(&request, q->data, sizeof(request));
    if (request.reserved || !request.count || request.count > 4096u ||
        (request.va & 3ULL) || request.va < UINT64_C(0x40000000) ||
        request.va > FN3_CODE_LIMIT ||
        (uint64_t)request.count > FN3_CODE_LIMIT - request.va)
        return FX_ARGUMENT;
    a->value[0] = (uint64_t)(uint32_t)
        fx_card_boot_code_writable((uintptr_t)request.va, request.count);
    return FX_OK;
}

static FxResult code_write(const FxServiceRequest *q)
{
    if (q->bytes < 16u || q->bytes > 16u + 512u)
        return FX_ARGUMENT;
    uint64_t va = 0u;
    uint32_t bytes = 0u, reserved = 0u;
    memcpy(&va, q->data, 8u);
    memcpy(&bytes, q->data + 8u, 4u);
    memcpy(&reserved, q->data + 12u, 4u);
    if (reserved || !bytes || bytes > 512u || q->bytes != 16u + bytes ||
        (va & 3ULL) || !code_range_ok(va, bytes) ||
        !fx_card_boot_code_writable((uintptr_t)va, bytes))
        return FX_ARGUMENT;
    return fx_card_boot_code_write((uintptr_t)va, q->data + 16u, bytes);
}

static FxResult install_report(FxZ63PortState *port,
                               const FxServiceRequest *q, FxServiceReply *a)
{
    (void)port;
#if defined(__aarch64__)
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Range) || !port)
        return FX_ARGUMENT;
    FxZ63Fn3Range request;
    memcpy(&request, q->data, sizeof(request));
    uint32_t size = report_size();
    if (request.reserved || size < 16u || size > 256u ||
        request.va != FN3_REPORT_SITE ||
        !fx_card_boot_code_writable((uintptr_t)request.va, size))
        return FX_ARGUMENT;
    FxResult result = fx_card_boot_code_write((uintptr_t)request.va,
                                              fx_z63_fn3_report, size);
    if (result != FX_OK)
        return result;
    uint64_t state_va = (uint64_t)(uintptr_t)&port->fn3_report[0];
    result = fx_card_boot_code_write((uintptr_t)(request.va + size - 8u),
                                     &state_va, 8u);
    if (result != FX_OK)
        return result;
    a->value[0] = size;
    return FX_OK;
#else
    (void)q; (void)a;
    return FX_CAPABILITY;
#endif
}

/* Stock value of each data word changed for the plugin. The camera tables it
 * changes point at rows the plugin wrote into code pages, so they must not
 * outlive it. The service runs one call at a time. */
#define FN3_SAVED_WORDS 32u
static struct { uint64_t va; uint32_t stock, value; } s_fn3_saved[FN3_SAVED_WORDS];
static uint32_t s_fn3_saved_count, s_fn3_saved_owner, s_fn3_saved_generation;
static uint32_t s_fn3_code_live;

static uint32_t saved_index(uint64_t va)
{
    uint32_t i = 0u;
    while (i < s_fn3_saved_count && s_fn3_saved[i].va != va) ++i;
    return i;
}

static int held_by_other(const FxPlatformOwner *owner)
{
    return (s_fn3_saved_count || s_fn3_code_live) && s_fn3_saved_owner &&
        (owner->owner != s_fn3_saved_owner || owner->generation != s_fn3_saved_generation);
}

static void claim(const FxPlatformOwner *owner)
{
    s_fn3_saved_owner = owner->owner;
    s_fn3_saved_generation = owner->generation;
}

void z63_svc_fn3_detach(const FxPlatformOwner *owner)
{
    if (!owner || owner->owner != s_fn3_saved_owner ||
        owner->generation != s_fn3_saved_generation)
        return;
    /* The code goes first: it points into the rows. A power-off restores all
     * code pages at once, so it is skipped here to keep that path short. */
    if (s_fn3_code_live && !fx_card_port_boot_aborted()) {
        s_fn3_code_live = 0u;
        for (uint32_t i = 0u; i < FN3_COUNT(fn3_sites); ++i) {
            const FxZ63Fn3Site *site = &fn3_sites[i];
            if (*(const volatile uint32_t *)(uintptr_t)site->va == site->target &&
                fx_card_boot_code_write((uintptr_t)site->va, &site->stock, 4u) != FX_OK)
                s_fn3_code_live = 1u;
        }
        /* Rows still in use must stay reachable. The next owner may retry. */
        if (s_fn3_code_live) {
            s_fn3_saved_owner = 0u;
            return;
        }
    }
    while (s_fn3_saved_count) {
        uint32_t i = --s_fn3_saved_count;
        _Atomic uint32_t *word = (_Atomic uint32_t *)(uintptr_t)s_fn3_saved[i].va;
        /* Leave a word alone if the camera has changed it since. */
        if (atomic_load_explicit(word, memory_order_acquire) == s_fn3_saved[i].value)
            atomic_store_explicit(word, s_fn3_saved[i].stock, memory_order_release);
    }
}

static FxResult store_words(const FxPlatformOwner *owner, const FxServiceRequest *q)
{
    if (!q->bytes || q->bytes > 32u * (uint32_t)sizeof(FxZ63Fn3Word) ||
        q->bytes % (uint32_t)sizeof(FxZ63Fn3Word))
        return FX_ARGUMENT;
    uint32_t count = q->bytes / (uint32_t)sizeof(FxZ63Fn3Word);
    FxZ63Fn3Word words[32];
    memcpy(words, q->data, q->bytes);
    for (uint32_t i = 0u; i < count; ++i)
        if (words[i].reserved || !store_word_ok(words[i].va, words[i].value))
            return FX_ARGUMENT;
    if (held_by_other(owner))
        return FX_BUSY;
    uint32_t fresh = 0u;
    for (uint32_t i = 0u; i < count; ++i)
        fresh += saved_index(words[i].va) == s_fn3_saved_count;
    if (fresh > FN3_SAVED_WORDS - s_fn3_saved_count)
        return FX_BUSY;
    claim(owner);
    for (uint32_t i = 0u; i < count; ++i) {
        _Atomic uint32_t *word = (_Atomic uint32_t *)(uintptr_t)words[i].va;
        uint32_t slot = saved_index(words[i].va);
        if (slot == s_fn3_saved_count) {
            s_fn3_saved[slot].va = words[i].va;
            s_fn3_saved[slot].stock = atomic_load_explicit(word, memory_order_acquire);
            ++s_fn3_saved_count;
        }
        s_fn3_saved[slot].value = words[i].value;
        atomic_store_explicit(word, words[i].value, memory_order_release);
    }
    return FX_OK;
}

static FxResult patch_many(const FxPlatformOwner *owner, const FxServiceRequest *q)
{
    if (!q->bytes || q->bytes > 32u * (uint32_t)sizeof(FxZ63Fn3Patch) ||
        q->bytes % (uint32_t)sizeof(FxZ63Fn3Patch))
        return FX_ARGUMENT;
    uint32_t count = q->bytes / (uint32_t)sizeof(FxZ63Fn3Patch);
    FxZ63Fn3Patch patches[32];
    memcpy(patches, q->data, q->bytes);
    for (uint32_t i = 0u; i < count; ++i) {
        uint64_t va = patches[i].va;
        if (!patch_ok(&patches[i]))
            return FX_ARGUMENT;
        uint32_t current = *(const volatile uint32_t *)(uintptr_t)va;
        if (current != patches[i].expected && current != patches[i].target)
            return FX_STALE;
    }
    if (held_by_other(owner))
        return FX_BUSY;
    claim(owner);
    s_fn3_code_live = 1u;
    for (uint32_t i = 0u; i < count; ++i) {
        uint64_t va = patches[i].va;
        uint32_t current = *(const volatile uint32_t *)(uintptr_t)va;
        if (current == patches[i].target)
            continue;
        if (!fx_card_boot_code_writable((uintptr_t)va, 4u))
            return FX_CAPABILITY;
        FxResult result = fx_card_boot_code_write((uintptr_t)va,
                                                  &patches[i].target, 4u);
        if (result != FX_OK)
            return result;
    }
    return FX_OK;
}

static FxResult set_report(FxZ63PortState *port, const FxServiceRequest *q)
{
    if (!port || q->bytes != (uint32_t)sizeof(FxZ63Fn3ReportState))
        return FX_ARGUMENT;
    FxZ63Fn3ReportState state;
    memcpy(&state, q->data, sizeof(state));
    if (state.reserved[0] || state.reserved[1] || state.enabled > 1u || state.latch > 1u)
        return FX_ARGUMENT;
    port->fn3_report[0] = state.enabled;
    port->fn3_report[1] = state.latch;
    return FX_OK;
}

static FxResult cfg_load(FxZ63PortState *port, FxServiceReply *a)
{
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return FX_STATE;
#if defined(__aarch64__) || defined(FX_Z63_FN3_HOST)
    uint8_t raw[64];
    uint32_t total = 0u;
    int32_t fd = fx_card_boot_open(0, FN3_CFG_PATH, FX_TEXT_READ);
    if (fd < 0)
        return FX_EMPTY;
    while (total < sizeof(raw)) {
        uint32_t chunk = 0u;
        uint32_t rc = fx_card_boot_read_native(0, fd, raw + total,
                                               (uint32_t)sizeof(raw) - total,
                                               &chunk);
        if (rc != 0u || chunk == 0u)
            break;
        if (chunk > sizeof(raw) - total)
            chunk = (uint32_t)sizeof(raw) - total;
        total += chunk;
    }
    (void)fx_card_boot_close(0, fd);
    memcpy(a->data, raw, total);
    a->bytes = total;
    return FX_OK;
#else
    (void)a;
    return FX_CAPABILITY;
#endif
}

static FxResult cfg_store(FxZ63PortState *port,
                          const FxServiceRequest *q)
{
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return FX_STATE;
    if (!q->bytes || q->bytes > 64u)
        return FX_ARGUMENT;
    return fx_z63_cfg_store(FN3_CFG_PATH, q->data, q->bytes,
                            &s_fn3_save_diag) == 0 ? FX_OK : FX_IO;
}

extern uint32_t fx_z63_photo_setting_get(uint32_t key);
extern uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value);

static FxResult settings_get(FxZ63PortState *port,
                             const FxServiceRequest *q, FxServiceReply *a)
{
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return FX_STATE;
    if (q->bytes != 12u)
        return FX_ARGUMENT;
    uint32_t keys[3];
    memcpy(keys, q->data, sizeof(keys));
    for (uint32_t i = 0u; i < 3u; ++i)
        a->value[i] = fx_z63_photo_setting_get(keys[i]);
    return FX_OK;
}

static FxResult settings_set(FxZ63PortState *port,
                             const FxServiceRequest *q)
{
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return FX_STATE;
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Setting) * 3u)
        return FX_ARGUMENT;
    FxZ63Fn3Setting settings[3];
    memcpy(settings, q->data, sizeof(settings));
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (fx_z63_photo_setting_set(settings[i].key, settings[i].value) != 1u ||
            fx_z63_photo_setting_get(settings[i].key) != settings[i].value)
            return FX_IO;
    }
    return FX_OK;
}

static FxResult publish_status(FxZ63PortState *port,
                               const FxServiceRequest *q)
{
    if (!port || q->bytes != (uint32_t)sizeof(FxZ63Fn3Status))
        return FX_ARGUMENT;
    FxZ63Fn3Status status;
    memcpy(&status, q->data, sizeof(status));
    if (status.reserved)
        return FX_ARGUMENT;
    atomic_store_explicit(&port->fn3_state, (uint32_t)status.state,
                          memory_order_release);
    port->fn3_applied = status.applied;
    port->fn3_cfg_enabled = status.cfg_enabled;
    port->fn3_cfg_valid_mask = status.cfg_valid_mask;
    for (uint32_t i = 0u; i < 3u; ++i)
        port->fn3_cfg_values[i] = status.cfg_values[i];
    port->fn3_cfg_save_rc = status.cfg_save_rc;
    port->fn3_cfg_save_count = status.cfg_save_count;
    port->fn3_cfg_ready = status.cfg_ready;
    port->fn3_cfg_restoring = status.cfg_restoring;
    s_fn3_save_diag.step = status.diag_step;
    s_fn3_save_diag.rc = status.diag_rc;
    s_fn3_save_diag.bytes = status.diag_bytes;
    return FX_OK;
}

static FxResult block_state(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes < 16u || q->bytes > 16u + 512u)
        return FX_ARGUMENT;
    FxZ63Fn3Block request;
    memcpy(&request, q->data, sizeof(request));
    uint32_t size = request.size;
    if (!size || size > 512u || q->bytes != 16u + size ||
        !read_address_ok(request.va + request.offset, size))
        return FX_ARGUMENT;
    uint64_t va = request.va + request.offset;
    uint32_t zero = 1u, same = 1u;
    for (uint32_t i = 0u; i < size; ++i) {
        uint8_t current = *(const volatile uint8_t *)(uintptr_t)(va + i);
        uint8_t want = q->data[16u + i];
        if (current) zero = 0u;
        if (current != want) same = 0u;
        if (!zero && !same)
            break;
    }
    a->value[0] = (uint64_t)((zero ? 1u : 0u) | (same ? 2u : 0u));
    return FX_OK;
}

static FxResult report_state(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63Fn3Range))
        return FX_ARGUMENT;
    FxZ63Fn3Range request;
    memcpy(&request, q->data, sizeof(request));
    uint32_t size = report_size();
    if (request.reserved || !size || size < 16u || size > 256u ||
        (request.va & 3ULL) || !read_address_ok(request.va, size))
        return FX_ARGUMENT;
    uint32_t zero = 1u, same = 1u;
    for (uint32_t i = 0u; i + 8u < size; ++i) {
        uint8_t current = *(const volatile uint8_t *)(uintptr_t)(request.va + i);
#if defined(__aarch64__)
        uint8_t want = fx_z63_fn3_report[i];
#else
        uint8_t want = 0u;
#endif
        if (current) zero = 0u;
        if (current != want) same = 0u;
    }
    uint64_t literal = 0u;
    memcpy(&literal, (const void *)(uintptr_t)(request.va + size - 8u), 8u);
    a->value[0] = (uint64_t)((zero ? 1u : 0u) | (same ? 2u : 0u) |
                             (literal ? 4u : 0u));
    return FX_OK;
}

FxResult z63_svc_fn3_call(FxZ63PortState *port,
                          const FxPlatformOwner *owner,
                          const FxServiceRequest *q,
                          FxServiceReply *a)
{
    if (!port || !owner || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    a->bytes = 0u;
    switch (op) {
    case FX_Z63_FN3_READ: return read_words(q, a);
    case FX_Z63_FN3_CODE_WRITABLE: return code_writable(q, a);
    case FX_Z63_FN3_CODE_WRITE: return code_write(q);
    case FX_Z63_FN3_INSTALL_REPORT: return install_report(port, q, a);
    case FX_Z63_FN3_STORE_WORDS: return store_words(owner, q);
    case FX_Z63_FN3_PATCH_MANY: return patch_many(owner, q);
    case FX_Z63_FN3_SET_REPORT: return set_report(port, q);
    case FX_Z63_FN3_CFG_LOAD: return q->bytes ? FX_ARGUMENT : cfg_load(port, a);
    case FX_Z63_FN3_CFG_STORE: return cfg_store(port, q);
    case FX_Z63_FN3_SETTINGS_GET: return settings_get(port, q, a);
    case FX_Z63_FN3_SETTINGS_SET: return settings_set(port, q);
    case FX_Z63_FN3_PUBLISH_STATUS: return publish_status(port, q);
    case FX_Z63_FN3_REPORT_SIZE:
        if (q->bytes)
            return FX_ARGUMENT;
        a->value[0] = report_size();
        return FX_OK;
    case FX_Z63_FN3_REPORT_STATE: return report_state(q, a);
    case FX_Z63_FN3_BLOCK_STATE: return block_state(q, a);
    default:
        return FX_ARGUMENT;
    }
}
