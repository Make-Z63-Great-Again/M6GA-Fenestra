/* z63_font_glyph_present() with small made-up fonts of both layouts, and with a real one when a file is given. */
#include "port.h"
#include "resources.h"
#include "z63_feature_catalog.h"
#include "zh_font_loader.h"
#include "sdk_services/z63_callbacks.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *p) { (void)p; return 0; }
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *p, uint32_t id) { (void)p; (void)id; return 0; }
FxResult fx_z63_callback_call(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    return FX_STATE;
}
int fx_z63_font_callback_result(FxResult r) { return (int)r; }

static uint64_t ptrs_slot;
static const struct z63_font_ops ops = {.ptrs_slot = &ptrs_slot, .stock_ptrs_va = 0x1000u};
static struct z63_font_block_hdr *block;
static uint8_t *hif;

static void put(uint32_t at, uint32_t v, uint32_t bytes) { for (uint32_t i = 0; i < bytes; ++i) hif[at + i] = (uint8_t)(v >> (8u * i)); }
static int has(uint32_t cp) { return z63_font_glyph_present(&ops, cp); }

static void small_font(uint32_t flags)
{
    const uint32_t header = flags & 2u ? 0x40u : 0x34u, cmap = header + (flags & 4u ? 0x10u : 0u);
    memset(hif, 0, 4096u);
    memcpy(hif, "hif\1", 4u);
    put(6u, flags, 2u);
    put(0x28u, header, 4u); put(0x2cu, cmap + 2u + 4u * 6u, 4u);
    put(cmap, 4u, 2u);                                     /* the first range is always empty */
    put(cmap + 8u, 0x20u, 2u); put(cmap + 10u, 2u, 2u); put(cmap + 12u, 0x5fu, 2u);
    put(cmap + 14u, 0x5f00u, 2u); put(cmap + 16u, 0x61u, 2u); put(cmap + 18u, 2u, 2u);
    put(cmap + 20u, 0x8bbeu, 2u); put(cmap + 22u, 0x63u, 2u); put(cmap + 24u, 1u, 2u);
    block->hif_size = 512u;
}

int main(int argc, char **argv)
{
    block = calloc(1u, sizeof *block + 1048576u);
    hif = (uint8_t *)(block + 1);
    block->magic = Z63_FONT_BLOCK_MAGIC;
    block->stock_ptrs_va = ops.stock_ptrs_va;
    ptrs_slot = (uintptr_t)block + offsetof(struct z63_font_block_hdr, ram_ptrs);
    const uint32_t kinds[] = {0u, 2u, 4u, 6u};
    for (uint32_t i = 0u; i < 4u; ++i) {
        small_font(kinds[i]);
        assert(has(0x20u) && has(0x7eu) && !has(0x7fu) && !has(0u));
        assert(has(0x5f00u) && has(0x5f01u) && !has(0x5f02u) && !has(0x5effu) && has(0x8bbeu) && !has(0x8bbfu));
    }
    /* what cannot be read is not called missing */
    small_font(6u); memcpy(hif, "HIF", 3u); assert(has(0x5f02u));
    small_font(6u); put(0x2cu, 0x4000u, 4u); assert(has(0x5f02u));
    small_font(6u); put(0x50u, 5u, 2u); assert(has(0x5f02u));
    small_font(6u); ptrs_slot = ops.stock_ptrs_va; assert(has(0x5f02u));
    ptrs_slot = (uintptr_t)block + offsetof(struct z63_font_block_hdr, ram_ptrs);
    if (argc > 1) {
        FILE *f = fopen(argv[1], "rb");
        assert(f);
        block->hif_size = (uint32_t)fread(hif, 1u, 1048576u, f);
        fclose(f);
        for (int i = 2; i < argc; ++i) printf("%d", has((uint32_t)strtoul(argv[i], 0, 16)));
    }
    free(block);
    return 0;
}
