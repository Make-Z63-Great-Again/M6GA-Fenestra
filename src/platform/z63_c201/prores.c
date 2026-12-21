#include "prores.h"
#include "opengate.h"
#include "item51.h"
#include "port.h"
#include "prores_writer.h"
#include "prores_writer_routes.h"

extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);
extern uint32_t fx_z63_video_native_set(uint32_t, uint32_t);

#if defined(__aarch64__)
#define PRORES_MOVIE_STATE (*(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa03d857e0))
#else
extern uint32_t fx_test_z63_movie_state;
#define PRORES_MOVIE_STATE fx_test_z63_movie_state
#endif

static int native_get(uint32_t key, uint32_t *value)
{
    return fx_z63_video_native_get(key, value) == 1u;
}

static FxResult native_set_verified(uint32_t key, uint32_t value, uint32_t *readback)
{
    uint32_t observed = 0u;
    if (fx_z63_video_native_set(key, value) != 1u) return FX_IO;
    if (!native_get(key, &observed)) return FX_STATE;
    if (readback) *readback = observed;
    return observed == value ? FX_OK : FX_INTEGRITY;
}

/* Undo a half-applied selection and keep it retryable: a rollback that cannot
 * verify the native readback leaves the capture pending for the next request. */
static FxResult fail_apply(FxZ63PortState *port, FxResult result)
{
    (void)fx_z63_prores_restore(port, 0u);
    if (port->prores_captured) {
        port->prores_pending = 1u;
        atomic_store_explicit(&port->prores_deferred, 1u, memory_order_release);
    }
    return result;
}

uint32_t fx_z63_prores_movie_state(void)
{
    return PRORES_MOVIE_STATE;
}

int fx_z63_prores_read(FxZ63PortState *port, uint32_t *value, uint32_t *readable,
                       uint32_t *writable, uint32_t movie, int admitted)
{
    uint32_t type = 0u, tone = 0u;
    if (value) *value = 0u;
    if (readable) *readable = 0u;
    if (writable) *writable = 0u;
    if (!port || !value || !readable || !writable) return 0;
    if (!native_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
        !native_get(FX_Z63_PRO_RES_TONE_KEY, &tone)) return 0;
    /* Nikon exposes SDR (0) and N-Log (2) on the ProRes Tone page. */
    const int active = type == FX_Z63_PRO_RES_TYPE && tone <= 2u;
    const int enabled = fx_z63_item51_master(&port->item51) != 0;
    const uint32_t grade = enabled && active ? (port->prores_grade & 3u) : FX_Z63_PRO_RES_HQ;
    /* The row is always readable: choosing HQ from another file type is the
     * stock type switch. G2 selects the grade; G4 must publish the same grade
     * to the writer. Only HQ is native. 422/LT/Proxy stay unavailable until the
     * writer hooks agree. */
    *readable = 1u;
    *value = grade;
    *writable = enabled && (grade == FX_Z63_PRO_RES_HQ ||
                 (FX_Z63_PRO_RES_WRITER &&
                  fx_z63_prores_writer_route_available(port))) &&
        movie == 0u && admitted ? 1u : 0u;
    return 1;
}

FxResult fx_z63_prores_apply(FxZ63PortState *port, uint32_t value, uint32_t movie, int admitted)
{
    uint32_t type = 0u, tone = 0u;
    if (!port || value >= 4u) return FX_ARGUMENT;
    /* The ProRes grade row follows the Fenestra master switch like the H.265
     * and N-RAW tiers: Off keeps the stock HQ type and the stock writer. */
    if (!fx_z63_item51_master(&port->item51)) return FX_CAPABILITY;
    if (!native_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
        !native_get(FX_Z63_PRO_RES_TONE_KEY, &tone)) return FX_STATE;
    if (movie != 0u) return FX_BUSY;
    if (!admitted) return FX_INTERRUPTED;
    if (value != FX_Z63_PRO_RES_HQ) {
        if (!FX_Z63_PRO_RES_WRITER || !port->prores_writer_ready) return FX_CAPABILITY;
        if (!port->prores_writer_active) {
            FxResult install = fx_z63_prores_writer_install(port);
            if (install != FX_OK) return install;
        }
    }
    if (!port->prores_captured) {
        port->prores_saved_type = type;
        port->prores_saved_tone = tone;
        port->prores_captured = 1u;
    }
    FxResult result = FX_OK;
    if (type != FX_Z63_PRO_RES_TYPE)
        result = native_set_verified(FX_Z63_PRO_RES_FILE_TYPE_KEY, FX_Z63_PRO_RES_TYPE, &type);
    /* HQ keeps the operator's current ProRes tone; it never invents an N-Log state. */
    if (result == FX_OK && tone > 2u)
        result = native_set_verified(FX_Z63_PRO_RES_TONE_KEY, 0u, &tone);
    if (result != FX_OK) return fail_apply(port, result);
    if (!native_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
        !native_get(FX_Z63_PRO_RES_TONE_KEY, &tone) ||
        type != FX_Z63_PRO_RES_TYPE || tone > 2u) return fail_apply(port, FX_INTEGRITY);
    port->prores_grade = fx_z63_prores_writer_type_value(value);
    port->prores_restore = 0u;
#if FX_Z63_PRO_RES_WRITER
    if (value == FX_Z63_PRO_RES_HQ) {
        /* HQ renders through the stock NCTG getter even when the same lease
         * previously selected a ProRes grade: drop the pointer now. */
        fx_z63_prores_writer_restore(port);
    } else {
        /* Install/refresh the NCTG pointer for the current lease. */
        FxResult writer = fx_z63_prores_writer_install(port);
        if (writer != FX_OK) return fail_apply(port, writer);
    }
#endif
    return FX_OK;
}

void fx_z63_prores_master_off(FxZ63PortState *port)
{
    if (!port) return;
    /* The stock stop owns the release order while recording; keep the captured
     * settings and let the next restore retry once the movie state is idle. */
    if (PRORES_MOVIE_STATE != 0u) {
        if (port->prores_captured) {
            port->prores_pending = 1u;
            atomic_store_explicit(&port->prores_deferred, 1u, memory_order_release);
        }
#if FX_Z63_PRO_RES_WRITER
        fx_z63_prores_writer_restore(port);
#endif
        return;
    }
    (void)fx_z63_prores_restore(port, 0u);
#if FX_Z63_PRO_RES_WRITER
    fx_z63_prores_writer_restore(port);
#endif
}

FxResult fx_z63_prores_restore(FxZ63PortState *port, uint32_t movie)
{
    if (!port) return FX_OK;
    /* The stock stop owns the release order while recording. Keep the captured
     * settings and retry after the movie state returns to idle. */
    if (movie != 0u) return FX_BUSY;
    FxResult result = FX_OK;
    if (port->prores_captured) {
        uint32_t type = 0u, tone = 0u;
        if (!native_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
            !native_get(FX_Z63_PRO_RES_TONE_KEY, &tone)) {
            result = FX_STATE;
        } else {
            if (port->prores_saved_type <= 15u && type != port->prores_saved_type)
                result = native_set_verified(FX_Z63_PRO_RES_FILE_TYPE_KEY,
                                             port->prores_saved_type, &type);
            if (result == FX_OK && port->prores_saved_tone <= 2u &&
                tone != port->prores_saved_tone)
                result = native_set_verified(FX_Z63_PRO_RES_TONE_KEY,
                                             port->prores_saved_tone, &tone);
            if (result == FX_OK) {
                port->prores_captured = 0u;
                port->prores_owner = 0u;
                port->prores_token = 0u;
                port->prores_grade = FX_Z63_PRO_RES_HQ;
            }
        }
        port->prores_restore = result == FX_OK ? 1u : (uint32_t)result;
    }
#if FX_Z63_PRO_RES_WRITER
    /* The current lease ends here: put the stock NCTG getter back even when a
     * partial settings restore is still pending. */
    fx_z63_prores_writer_restore(port);
#endif
    if (result == FX_OK) {
        port->prores_pending = 0u;
        atomic_store_explicit(&port->prores_deferred, 0u, memory_order_release);
    }
    return result;
}

static int prores_spin_lock(FxZ63PortState *port)
{
    uint32_t spins = 0u;
    while (atomic_exchange_explicit(&port->video_lock, 1u, memory_order_acquire)) {
        if (++spins >= 200000u) return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 1;
}

static void prores_unlock(FxZ63PortState *port)
{
    atomic_store_explicit(&port->video_lock, 0u, memory_order_release);
}

static int prores_retire_any(FxZ63PortState *port)
{
    for (uint32_t i = 0u; i < FX_Z63_PRO_RES_RETIRE_SLOTS; ++i)
        if (atomic_load_explicit(&port->prores_retire[i].state, memory_order_acquire) == 2u)
            return 1;
    return 0;
}

int fx_z63_prores_retire_queue(FxZ63PortState *port, FxPlatformOwner *owner, uint64_t token)
{
    if (!port || !owner) return 0;
    for (uint32_t i = 0u; i < FX_Z63_PRO_RES_RETIRE_SLOTS; ++i) {
        uint32_t free_state = 0u;
        if (!atomic_compare_exchange_strong_explicit(&port->prores_retire[i].state,
                                                     &free_state, 1u,
                                                     memory_order_acquire,
                                                     memory_order_relaxed))
            continue;
        atomic_store_explicit(&port->prores_retire[i].owner, (uintptr_t)owner,
                              memory_order_relaxed);
        atomic_store_explicit(&port->prores_retire[i].token, token, memory_order_relaxed);
        atomic_store_explicit(&port->prores_retire[i].state, 2u, memory_order_release);
        return 1;
    }
    return 0;
}

void fx_z63_prores_service_locked(FxZ63PortState *port)
{
    if (!port) return;
    for (uint32_t i = 0u; i < FX_Z63_PRO_RES_RETIRE_SLOTS; ++i) {
        if (atomic_load_explicit(&port->prores_retire[i].state,
                                 memory_order_acquire) != 2u) continue;
        /* A DETACH that could not take the lock left its identity here; only
         * the captured lease it names may be retired. */
        uintptr_t owner = atomic_load_explicit(&port->prores_retire[i].owner,
                                               memory_order_relaxed);
        uint64_t token = atomic_load_explicit(&port->prores_retire[i].token,
                                              memory_order_relaxed);
        if (port->prores_captured && port->prores_owner == owner &&
            !(token && port->prores_token && token != port->prores_token))
            port->prores_pending = 1u;
        atomic_store_explicit(&port->prores_retire[i].state, 0u, memory_order_release);
    }
    if (port->prores_pending && PRORES_MOVIE_STATE == 0u)
        (void)fx_z63_prores_restore(port, 0u);
    atomic_store_explicit(&port->prores_deferred, port->prores_pending ? 1u : 0u,
                          memory_order_release);
}

void fx_z63_prores_service(FxZ63PortState *port)
{
    if (!port) return;
    if (!atomic_load_explicit(&port->prores_deferred, memory_order_acquire) &&
        !prores_retire_any(port)) return;
    if (!prores_spin_lock(port)) return;
    fx_z63_prores_service_locked(port);
    prores_unlock(port);
}

void fx_z63_prores_stop_drained(FxZ63PortState *port, uint32_t movie)
{
    if (!port || movie != 0u) return;
    /* The record release hook runs on the storage path, not under video_lock.
     * Deferred state is an atomic mirror; the spin keeps the one stop callback,
     * and the module worker tick retries if a service call still holds it. */
    if (!atomic_load_explicit(&port->prores_deferred, memory_order_acquire) &&
        !prores_retire_any(port)) return;
    if (!prores_spin_lock(port)) return;
    fx_z63_prores_service_locked(port);
    prores_unlock(port);
}

/* Stock 0x40D223B4 copies one of the first 12 rows of 0x42B72828, then
 * 0x40D223F0 stores its bps word. Grade rates share the writer's
 * 220/147/102/45 table and round to the stock 0x100000 bps unit. */
#define PRORES_RATE_ROWS 12u

#if FX_Z63_PRO_RES_WRITER
static uint64_t prores_rate_word(uint32_t row, uint32_t word)
{
#if defined(__aarch64__)
    const volatile uint64_t *table =
        (const volatile uint64_t *)(uintptr_t)UINT64_C(0x42b72828);
    return table[row * 3u + word];
#else
    extern uint64_t fx_test_z63_prores_rate_word(uint32_t, uint32_t)
        __attribute__((weak));
    if (!fx_test_z63_prores_rate_word) return 0u;
    return fx_test_z63_prores_rate_word(row, word);
#endif
}
#endif

uint64_t fx_z63_prores_row_bps(const volatile uint64_t *row, uint64_t stock_bps)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !row || !stock_bps || !fx_z63_item51_master(&port->item51))
        return stock_bps;
    uint64_t bps = stock_bps;
#if FX_Z63_PRO_RES_WRITER
    static const uint32_t rate_num[4] = {220u, 147u, 102u, 45u};
    if (!port->prores_writer_active ||
        !fx_z63_prores_writer_route_available(port))
        goto open_gate;
    uint32_t type = 0u, tone = 0u;
    if (!native_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
        type != FX_Z63_PRO_RES_TYPE ||
        !native_get(FX_Z63_PRO_RES_TONE_KEY, &tone) || tone > 2u)
        goto open_gate;
    const uint32_t grade = port->prores_grade & 3u;
    if (grade == FX_Z63_PRO_RES_HQ || grade > FX_Z63_PRO_RES_PROXY)
        goto open_gate;
    uint32_t hit = 0u;
    for (uint32_t k = 0u; k < PRORES_RATE_ROWS; ++k) {
        if (prores_rate_word(k, 0u) == row[0] &&
            prores_rate_word(k, 1u) == row[1] &&
            prores_rate_word(k, 2u) == stock_bps) {
            hit = 1u;
            break;
        }
    }
    if (!hit) goto open_gate;
    const uint64_t den = 220u;
    const uint64_t scaled =
        ((stock_bps * (uint64_t)rate_num[grade] + (den << 19)) / (den << 20)) << 20;
    if (scaled) bps = scaled;
#else
    goto open_gate;
#endif
open_gate:
    /* The row must describe the full-height frame the latched plan records.
     * Only a stock row of the plan's own width and 16:9 height is rewritten;
     * anything else keeps the bps it had. */
    {
        uint64_t open_num = 0u, open_den = 0u;
        if (fx_z63_opengate_prores_row(row, &open_num, &open_den)) {
            uint64_t scaled_open = bps / open_den * open_num + (bps % open_den) * open_num / open_den;
            if (scaled_open) bps = scaled_open;
        }
    }
    return bps;
}
