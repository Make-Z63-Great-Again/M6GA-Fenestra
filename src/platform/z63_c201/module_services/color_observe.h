#ifndef Z63_COLOR_OBSERVE_H
#define Z63_COLOR_OBSERVE_H
/* Only the report task touches media. Counters are cumulative per boot. */
enum {
    CO_VIEW, CO_FILE, CO_ERR, CO_COMMIT, CO_ACTIVE, CO_STAGE, CO_PR, CO_RGB, CO_NLG,
    CO_M1, CO_VA, CO_COLR, CO_NCTG,
    CO_MODE, CO_ROW_IN, CO_ROW_SRC, CO_ROW_BYTES, CO_VA_IN, CO_VA_NATIVE,
    CO_M1_IN, CO_COLR_IN, CO_BADGE_IN, CO_BADGE, CO_ROW_GATE, CO_VA_HASH, CO_GAMUT, CO_HUD, CO_MENU, CO_COUNT
};
#if defined(FX_FREESTANDING) && defined(__aarch64__) && defined(FX_CARD_PORT_INPUTS)
#include <stdatomic.h>
typedef struct { uint32_t at, phase, session, v[CO_COUNT]; } ColorSample;
typedef struct {
    ColorSample rows[23], first_hud;
    uint32_t first_hud_seq;
    uint32_t count, saved, changed, last, retries, page;
} ColorReport;

extern ColorReport color_report __attribute__((visibility("hidden")));
extern _Atomic uint32_t fx_color_obs[CO_COUNT] __attribute__((visibility("hidden")));
#define CO_SET(i,x) atomic_store_explicit(&fx_color_obs[i], (uint32_t)(x), memory_order_relaxed)
#define CO_HIT(i) ((void)atomic_fetch_add_explicit(&fx_color_obs[i], 1u, memory_order_relaxed))
static inline void CO_ROW(uint32_t nlg, uint32_t code) {
    const unsigned shift = nlg ? 0u : 16u;
    uint32_t old = atomic_load_explicit(&fx_color_obs[CO_ROW_GATE], memory_order_relaxed);
    uint32_t next;
    do {
        next = (old & ~(65535u << shift)) | (code << shift);
    } while (!atomic_compare_exchange_weak_explicit(&fx_color_obs[CO_ROW_GATE],
             &old, next, memory_order_relaxed, memory_order_relaxed));
}
static inline uint32_t co_hash(const char *name) {
    uint32_t h = 0u;
    for (unsigned i = 0; i < 64u && name[i]; ++i) h = 33u * h + (uint8_t)name[i];
    return h;
}
#else
#define CO_ROW(n,x) ((void)0)
#define CO_SET(i,x) ((void)0)
#define CO_HIT(i) ((void)0)
#endif
#endif
