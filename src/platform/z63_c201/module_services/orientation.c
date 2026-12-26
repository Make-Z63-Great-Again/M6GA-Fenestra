#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "video_orientation.h"
#include <stdatomic.h>

enum { FX_ORIENT_MAX_CLIENTS = 16u };

typedef struct {
    _Atomic uint64_t token;
    _Atomic uint32_t owner;
    _Atomic uint32_t generation;
} OrientClient;

static _Atomic uint32_t g_lock;
static OrientClient g_clients[FX_ORIENT_MAX_CLIENTS];
static _Atomic uint64_t g_writer_token;
static _Atomic uint32_t g_writer_owner;
static _Atomic uint32_t g_writer_generation;

static int orient_take(void) {
    uint32_t tries = 0u;
    while (atomic_exchange_explicit(&g_lock, 1u, memory_order_acquire)) {
        if (++tries >= 200000u) return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void orient_give(void) {
    atomic_store_explicit(&g_lock, 0u, memory_order_release);
}

/* Lock-free membership check so ORIENTATION_STATUS never spins or returns FX_BUSY. */
static int client_is_attached(const FxPlatformOwner *owner, uint64_t token) {
    if (!owner || !token) return 0;
    for (uint32_t i = 0u; i < FX_ORIENT_MAX_CLIENTS; ++i) {
        if (atomic_load_explicit(&g_clients[i].token, memory_order_acquire) != token)
            continue;
        const uint32_t o = atomic_load_explicit(&g_clients[i].owner, memory_order_relaxed);
        const uint32_t g = atomic_load_explicit(&g_clients[i].generation, memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&g_clients[i].token, memory_order_acquire) == token &&
            o == owner->owner && g == owner->generation)
            return 1;
    }
    return 0;
}

static int writer_matches_locked(const FxPlatformOwner *owner, uint64_t token) {
    return owner && token &&
        atomic_load_explicit(&g_writer_token, memory_order_relaxed) == token &&
        atomic_load_explicit(&g_writer_owner, memory_order_relaxed) == owner->owner &&
        atomic_load_explicit(&g_writer_generation, memory_order_relaxed) == owner->generation;
}

static void writer_release_and_reset_locked(void) {
    atomic_store_explicit(&g_writer_token, 0u, memory_order_release);
    atomic_store_explicit(&g_writer_owner, 0u, memory_order_relaxed);
    atomic_store_explicit(&g_writer_generation, 0u, memory_order_relaxed);
    fx_orientation_stop();
}

static uint64_t stock_copy(uint64_t to, uint64_t from, uint64_t bytes) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint64_t (*)(uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_ORIENT_STOCK_COPY)(to, from, bytes);
#else
    (void)to; (void)from; (void)bytes;
    return 0u;
#endif
}

static uint64_t stock_close(uint64_t writer) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint64_t (*)(uint64_t))(uintptr_t)Z63_ORIENT_STOCK_CLOSE)(writer);
#else
    (void)writer;
    return 0u;
#endif
}

uint32_t fx_orientation_place(void) {
    const uint32_t a = fw_route(Z63_ORIENT_SAMPLE_SITE, Z63_ORIENT_SAMPLE_STOCK);
    const uint32_t b = fw_route(Z63_ORIENT_COPY_SITE, Z63_ORIENT_COPY_STOCK);
    const uint32_t c = fw_route(Z63_ORIENT_CLOSE_SITE, Z63_ORIENT_CLOSE_STOCK);
    return a ? a : b ? b : c;
}

uint32_t fx_orientation_posture(void) {
    static const uint8_t meaning[] = {POSTURE_LEVEL, POSTURE_NEEDS_CCW90, POSTURE_NEEDS_CW90, POSTURE_UPSIDE_DOWN};
    if (FW_AT(uint8_t, Z63_ORIENT_POSTURE_VALID) != 1u) return POSTURE_UNKNOWN;
    const uint32_t value = FW_AT(uint32_t, Z63_ORIENT_POSTURE_WORD);
    return value < sizeof(meaning) ? meaning[value] : POSTURE_UNKNOWN;
}

void fx_z63_orientation_sample(uint64_t writer) {
    if (!fx_z63_service_master_allowed()) return;
    fx_orientation_sample(writer);
}

uint64_t fx_z63_orientation_copy(uint64_t to, uint64_t from, uint64_t bytes, uint64_t writer) {
    if (!fx_z63_service_master_allowed()) return stock_copy(to, from, bytes);
    if ((uint32_t)bytes == FX_ORIENTATION_MATRIX_BYTES && writer && !(writer & 3u) && from) {
        const uint32_t width = FW_AT(uint32_t, writer + 0x518u);
        const uint32_t height = FW_AT(uint32_t, writer + 0x51cu);
        uint8_t buf[FX_ORIENTATION_MATRIX_BYTES];
        if (fx_orientation_build_matrix(writer, (const uint8_t *)(uintptr_t)from, width, height, buf))
            return stock_copy(to, (uint64_t)(uintptr_t)buf, bytes);
    }
    return stock_copy(to, from, bytes);
}

uint64_t fx_z63_orientation_close(uint64_t writer) {
    fx_orientation_close(writer);
    return stock_close(writer);
}

static int orient_entry_matches(uint32_t resource_op, const FxPlatformOwner *owner,
                                uint32_t entry_owner, uint32_t entry_gen) {
    return resource_op == FX_RESOURCE_PANIC || !owner ||
           (entry_owner == owner->owner && entry_gen == owner->generation);
}

static FxResult orient_attach(const FxPlatformOwner *owner, uint64_t token) {
    if (!owner) return FX_ARGUMENT;
    if (!orient_take()) return FX_BUSY;
    FxResult result = FX_BUSY;
    int free_idx = -1;
    for (uint32_t i = 0u; i < FX_ORIENT_MAX_CLIENTS; ++i) {
        const uint64_t cur = atomic_load_explicit(&g_clients[i].token, memory_order_relaxed);
        if (cur == token) {
            const uint32_t o = atomic_load_explicit(&g_clients[i].owner, memory_order_relaxed);
            const uint32_t g = atomic_load_explicit(&g_clients[i].generation, memory_order_relaxed);
            result = (o == owner->owner && g == owner->generation) ? FX_OK : FX_BUSY;
            free_idx = -1;
            break;
        }
        if (cur == 0u && free_idx < 0) free_idx = (int)i;
    }
    if (free_idx >= 0) {
        atomic_store_explicit(&g_clients[free_idx].owner, owner->owner, memory_order_relaxed);
        atomic_store_explicit(&g_clients[free_idx].generation, owner->generation, memory_order_relaxed);
        atomic_store_explicit(&g_clients[free_idx].token, token, memory_order_release);
        result = FX_OK;
    }
    orient_give();
    return result;
}

static void orient_detach_unlocked(uint32_t resource_op, const FxPlatformOwner *owner, uint64_t token) {
    for (uint32_t i = 0u; i < FX_ORIENT_MAX_CLIENTS; ++i) {
        uint64_t expected = token;
        if (atomic_load_explicit(&g_clients[i].token, memory_order_acquire) != token)
            continue;
        const uint32_t o = atomic_load_explicit(&g_clients[i].owner, memory_order_relaxed);
        const uint32_t g = atomic_load_explicit(&g_clients[i].generation, memory_order_relaxed);
        if (orient_entry_matches(resource_op, owner, o, g)) {
            (void)atomic_compare_exchange_strong_explicit(
                &g_clients[i].token, &expected, 0u,
                memory_order_acq_rel, memory_order_relaxed);
        }
    }
    uint64_t expected_writer = token;
    if (atomic_load_explicit(&g_writer_token, memory_order_acquire) == token) {
        const uint32_t wo = atomic_load_explicit(&g_writer_owner, memory_order_relaxed);
        const uint32_t wg = atomic_load_explicit(&g_writer_generation, memory_order_relaxed);
        if (orient_entry_matches(resource_op, owner, wo, wg) &&
            atomic_compare_exchange_strong_explicit(
                &g_writer_token, &expected_writer, 0u,
                memory_order_acq_rel, memory_order_relaxed)) {
            fx_orientation_stop();
        }
    }
}

static FxResult orient_detach(uint32_t resource_op, const FxPlatformOwner *owner, uint64_t token) {
    if (!orient_take()) {
        orient_detach_unlocked(resource_op, owner, token);
        return FX_OK;
    }
    for (uint32_t i = 0u; i < FX_ORIENT_MAX_CLIENTS; ++i) {
        if (atomic_load_explicit(&g_clients[i].token, memory_order_relaxed) != token)
            continue;
        const uint32_t o = atomic_load_explicit(&g_clients[i].owner, memory_order_relaxed);
        const uint32_t g = atomic_load_explicit(&g_clients[i].generation, memory_order_relaxed);
        if (orient_entry_matches(resource_op, owner, o, g)) {
            atomic_store_explicit(&g_clients[i].token, 0u, memory_order_release);
            atomic_store_explicit(&g_clients[i].owner, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_clients[i].generation, 0u, memory_order_relaxed);
        }
        break;
    }
    if (atomic_load_explicit(&g_writer_token, memory_order_relaxed) == token) {
        const uint32_t wo = atomic_load_explicit(&g_writer_owner, memory_order_relaxed);
        const uint32_t wg = atomic_load_explicit(&g_writer_generation, memory_order_relaxed);
        if (orient_entry_matches(resource_op, owner, wo, wg))
            writer_release_and_reset_locked();
    }
    orient_give();
    return FX_OK;
}

static FxResult orient_set(FxPlatformOwner *owner, uint64_t token,
                           const FxServiceRequest *q, FxServiceReply *a) {
    if (!orient_take()) return FX_BUSY;
    FxResult result;
    if (!client_is_attached(owner, token)) {
        result = FX_STALE;
    } else {
        const uint64_t wt = atomic_load_explicit(&g_writer_token, memory_order_relaxed);
        if (wt != 0u && !writer_matches_locked(owner, token)) {
            result = FX_BUSY;
        } else {
            result = fx_orientation_call(owner, ORIENTATION_SET, q, a);
            if (result == FX_OK && wt == 0u) {
                atomic_store_explicit(&g_writer_owner, owner->owner, memory_order_relaxed);
                atomic_store_explicit(&g_writer_generation, owner->generation, memory_order_relaxed);
                atomic_store_explicit(&g_writer_token, token, memory_order_release);
            }
        }
    }
    orient_give();
    return result;
}

static FxResult orientation_shared(uint32_t resource_op, FxPlatformOwner *owner,
                                   uint64_t token, const FxServiceRequest *q,
                                   FxServiceReply *a) {
    if (!token) return FX_ARGUMENT;
    if (resource_op == FX_RESOURCE_ATTACH)
        return orient_attach(owner, token);
    if (resource_op == FX_RESOURCE_DETACH || resource_op == FX_RESOURCE_PANIC)
        return orient_detach(resource_op, owner, token);
    if (resource_op != FX_RESOURCE_CALL) return FX_CAPABILITY;
    if (!owner || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX) return FX_ARGUMENT;
    const uint32_t op = (uint32_t)q->arg[2];
    if (op == ORIENTATION_STATUS) {
        /* Read-only posture/state query: lock-free for all attached clients, never FX_BUSY. */
        if (!client_is_attached(owner, token)) return FX_STALE;
        return fx_orientation_call(owner, ORIENTATION_STATUS, q, a);
    }
    if (op != ORIENTATION_SET) return FX_ARGUMENT;
    return orient_set(owner, token, q, a);
}

static void orientation_stop(void) {
    if (orient_take()) {
        for (uint32_t i = 0u; i < FX_ORIENT_MAX_CLIENTS; ++i) {
            atomic_store_explicit(&g_clients[i].token, 0u, memory_order_release);
            atomic_store_explicit(&g_clients[i].owner, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_clients[i].generation, 0u, memory_order_relaxed);
        }
        writer_release_and_reset_locked();
        orient_give();
    } else {
        for (uint32_t i = 0u; i < FX_ORIENT_MAX_CLIENTS; ++i)
            atomic_store_explicit(&g_clients[i].token, 0u, memory_order_release);
        atomic_store_explicit(&g_writer_token, 0u, memory_order_release);
        fx_orientation_stop();
    }
}

const FxZ63ModuleService fx_z63_orientation_service = {
    .stop = orientation_stop,
    .shared = orientation_shared,
};
