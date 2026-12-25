/* camera.photo.wav_shutter v2 on the Z6III C2.01; the service itself is src/services/shutter_sound.c.
 *
 * Two function entries of the firmware: where the shutter engine asks for a sound (the "request") and where samples
 * go to the sound output (the "submission"). */
#include "services.h"
#include "firmware.h"
#include "services/shutter_sound.h"

#define REQUEST_SITE  UINT64_C(0x40e4043c)
#define REQUEST_STOCK UINT32_C(0xf81c0ffe)
#define SUBMIT_SITE   UINT64_C(0x40d28024)
#define SUBMIT_STOCK  UINT32_C(0xd10243ff)
#define SPLIT_SITE    UINT64_C(0x40f88fb4)     /* cmp w20, #5 -> b 0x40f89004 while WAVS_AT_ONCE */
#define SPLIT_STOCK   UINT32_C(0x7100169f)
#define ENGINE        UINT64_C(0x40f89678)     /* the callback that only the shutter engine passes */
#define FROM_PIECE    UINT64_C(0x40e40408)     /* the three callers, by return address */
#define FROM_PLAY     UINT64_C(0x40e405a4)
#define FROM_BURST    UINT64_C(0x40e40608)
/* C2.01 shutter sound Types A-E (W1):
 *   phase 1 (1st curtain / start): {1, 11, 15, 19, 23}
 *   phase 2 (2nd curtain / end):   {2, 12, 16, 20, 24}
 * Short-exposure / preview IDs {0, 10, 14, 18, 22} map to FX_SHUTTER_WHOLE. */
#define W1_PHASE1_MASK UINT32_C(0x00888802)
#define W1_PHASE2_MASK UINT32_C(0x01111004)

/* x0..x8 and x30 as the firmware passed them; the entry code loads them again afterwards */
typedef struct { uint64_t x[9], lr; } Frame;

extern uint32_t fx_z63_shutter_pool_size(uint32_t pool);
extern void *fx_z63_shutter_pool_alloc(uint32_t bytes, uint32_t pool);
extern void fx_z63_shutter_stock_stop(void);

uint32_t fx_shutter_sound_place(void)
{
    const uint32_t a = fw_route(REQUEST_SITE, REQUEST_STOCK), b = fw_route(SUBMIT_SITE, SUBMIT_STOCK);
    const uint32_t c = fw_route(SPLIT_SITE, SPLIT_STOCK);
    return a ? a : b ? b : c;
}
uint8_t *fx_shutter_sound_memory(uint32_t bytes)
{
    const uint32_t need = bytes + 64u, pool = fx_z63_shutter_pool_size(0u) >= need ? 0u : 1u;
    uint8_t *block = fx_z63_shutter_pool_size(pool) >= need ? fx_z63_shutter_pool_alloc(need, pool) : 0;
    return block ? (uint8_t *)(((uintptr_t)block + 63u) & ~(uintptr_t)63u) : 0;
}
void fx_shutter_sound_sync(const void *samples, uint32_t bytes) { fw_flush((uintptr_t)samples, bytes); }
uint64_t fx_shutter_sound_ticks(void) { return fw_ticks(); }
uint64_t fx_shutter_sound_tick_rate(void) { return fw_rate(); }
void fx_shutter_sound_cut(void) { fx_z63_shutter_stock_stop(); }

/* The request: x0 the piece, x1 0 for a sound that is played once, x3 the callback. */
void fx_z63_shutter_request(Frame *f)
{
    if (!fx_z63_service_master_allowed()) return;
    if (f->x[3] != ENGINE) return;
    if (f->lr == FROM_PIECE) {
        const uint32_t w0 = (uint32_t)f->x[0];
        uint32_t piece = FX_SHUTTER_WHOLE;
        if (w0 < 32u) {
            if ((W1_PHASE1_MASK >> w0) & 1u) piece = FX_SHUTTER_FIRST;
            else if ((W1_PHASE2_MASK >> w0) & 1u) piece = FX_SHUTTER_SECOND;
        }
        fx_shutter_sound_asked(piece, 1);
    } else if (f->lr == FROM_BURST || (f->lr == FROM_PLAY && !(uint32_t)f->x[1])) {
        fx_shutter_sound_asked(FX_SHUTTER_WHOLE, 0);
    }
}
/* The submission: x0 the samples, x1 bytes of a piece, x2 pieces. */
void fx_z63_shutter_submit(Frame *f)
{
    if (!fx_z63_service_master_allowed()) return;
    const uint64_t stock = (uint64_t)(uint32_t)f->x[1] * (uint32_t)f->x[2];
    const uint8_t *samples;
    uint64_t bytes = stock;
    if (!fx_shutter_sound_output(&samples, &bytes)) return;
    f->x[0] = (uint64_t)(uintptr_t)samples;
    if (bytes == stock) return;
    const uint32_t pieces = bytes / 4u > 0xffffu ? 2u : 1u;        /* a piece has a 16 bit frame count */
    f->x[1] = bytes / pieces;
    f->x[2] = pieces;
}

const FxZ63ModuleService fx_z63_shutter_sound_service = {.call = fx_shutter_sound_call, .stop = fx_shutter_sound_stop};
