#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "shutter_sound.h"

typedef struct { uint64_t x[9], lr; } Frame;

static uint32_t pool_size(uint32_t pool) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_SHUTTER_POOL_SIZE)(pool);
#else
    (void)pool;
    return 0u;
#endif
}

static void *pool_alloc(uint32_t bytes, uint32_t pool) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((void *(*)(uint32_t, uint32_t))(uintptr_t)Z63_SHUTTER_POOL_ALLOC)(bytes, pool);
#else
    (void)bytes; (void)pool;
    return 0;
#endif
}

uint32_t fx_shutter_sound_place(void) {
    const uint32_t a = fw_route(Z63_SHUTTER_REQ_SITE, Z63_SHUTTER_REQ_STOCK);
    const uint32_t b = fw_route(Z63_SHUTTER_SUB_SITE, Z63_SHUTTER_SUB_STOCK);
    const uint32_t c = fw_route(Z63_SHUTTER_SPL_SITE, Z63_SHUTTER_SPL_STOCK);
    return a ? a : b ? b : c;
}

uint8_t *fx_shutter_sound_memory(uint32_t bytes) {
    const uint32_t need = bytes + 64u;
    const uint32_t pool = pool_size(0u) >= need ? 0u : 1u;
    uint8_t *block = pool_size(pool) >= need ? (uint8_t *)pool_alloc(need, pool) : 0;
    return block ? (uint8_t *)(((uintptr_t)block + 63u) & ~(uintptr_t)63u) : 0;
}

void fx_shutter_sound_sync(const void *samples, uint32_t bytes) { fw_flush((uintptr_t)samples, bytes); }
uint64_t fx_shutter_sound_ticks(void) { return fw_ticks(); }
uint64_t fx_shutter_sound_tick_rate(void) { return fw_rate(); }

void fx_shutter_sound_cut(void) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(void))(uintptr_t)Z63_SHUTTER_STOCK_STOP)();
#endif
}

void fx_z63_shutter_request(Frame *f) {
    if (!fx_z63_service_master_allowed()) return;
    if (f->x[3] != Z63_SHUTTER_ENGINE) return;
    if (f->lr == Z63_SHUTTER_FROM_PIECE) {
        const uint32_t w0 = (uint32_t)f->x[0];
        uint32_t piece = FX_SHUTTER_WHOLE;
        if (w0 < 32u) {
            if ((Z63_SHUTTER_W1_PHASE1 >> w0) & 1u) piece = FX_SHUTTER_FIRST;
            else if ((Z63_SHUTTER_W1_PHASE2 >> w0) & 1u) piece = FX_SHUTTER_SECOND;
        }
        fx_shutter_sound_asked(piece, 1);
    } else if (f->lr == Z63_SHUTTER_FROM_BURST ||
               (f->lr == Z63_SHUTTER_FROM_PLAY && !(uint32_t)f->x[1])) {
        fx_shutter_sound_asked(FX_SHUTTER_WHOLE, 0);
    }
}

void fx_z63_shutter_submit(Frame *f) {
    if (!fx_z63_service_master_allowed()) return;
    const uint64_t stock = (uint64_t)(uint32_t)f->x[1] * (uint32_t)f->x[2];
    const uint8_t *samples;
    uint64_t bytes = stock;
    if (!fx_shutter_sound_output(&samples, &bytes)) return;
    f->x[0] = (uint64_t)(uintptr_t)samples;
    if (bytes == stock) return;
    const uint32_t pieces = bytes / 4u > 0xffffu ? 2u : 1u;
    f->x[1] = bytes / pieces;
    f->x[2] = pieces;
}

const FxZ63ModuleService fx_z63_shutter_sound_service = {.call = fx_shutter_sound_call, .stop = fx_shutter_sound_stop};
