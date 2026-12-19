#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../src/platform/z63_c201/resources.h"
#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/ai_models.h"
#include "../src/platform/z63_c201/ai_menu.h"
#include "../include/z63_assets.h"
#include "../include/z63_fw_addrs.h"
#include "../include/h265_log3g10.h"

#define MOCK_POOL_SIZE Z63_IPU_POOL_MAX_BYTES
#define MOCK_POOL_BASE 0x0A00200000ULL
#define MOCK_DESC_VA   (MOCK_POOL_BASE + 0x007E0000ULL)
#define MOCK_TBL_VA    (MOCK_POOL_BASE + 0x007E89D0ULL)
#define MOCK_PCNNP_OFF 0x00AEC000U
#define MOCK_SPAN_TOTAL 0x00860000U
#define MOCK_ROM_BASE  0x42230000ULL
#define MOCK_ROM_END   0x42960000ULL
#define MOCK_ROM_SIZE  ((uint32_t)(MOCK_ROM_END - MOCK_ROM_BASE))
#define MAX_VFILES     16

_Static_assert(MOCK_PCNNP_OFF + MOCK_SPAN_TOTAL == Z63_IPU_POOL_MAX_BYTES,
               "C2.01 stock IPU pool extent");

typedef struct mock_file {
    char path[64];
    uint8_t *data;
    uint32_t size;
    int open;
    uint32_t pos;
} mock_file_t;

typedef struct mock_env {
    uint8_t *pool;
    uint8_t *rom;
    uint64_t pool_base_reg;
    uint64_t desc_ptr_reg;
    uint32_t load_cnt_reg;
    mock_file_t files[MAX_VFILES];
    uint32_t nfiles;
    int force_lock_busy;
    uint32_t lock_ok_calls;
    uint32_t unlock_calls;
} mock_env_t;

static FxZ63PortState g_port;
static mock_env_t g_env;
static struct z63_font_cache g_cache;
static uint64_t g_ptrs_slot;
static uint64_t g_sizes_slot;
static uint64_t g_stock_ptrs[Z63_FONT_TABLE_ENTRIES];
static uint32_t g_stock_sizes[Z63_FONT_TABLE_ENTRIES];
static int g_selftest;

static uint8_t g_code[0x2000];
static uint8_t g_cave[0x1000];
static uint8_t g_eg[0x2000];

static const uint32_t k_log_slots[10] = {
    0x7100091Fu, 0x9A890179u, 0x12003C08u, 0x7107D41Fu, 0x540000A1u,
    0x12003C08u, 0x12003C08u, 0xA9BD5FFEu, 0xB40000E0u, 0xF81E0FFEu
};

void *fx_memcpy(void *dst, const void *src, size_t bytes)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < bytes; i++)
        d[i] = s[i];
    return dst;
}

void *fx_memset(void *dst, int value, size_t bytes)
{
    uint8_t *d = (uint8_t *)dst;
    for (size_t i = 0; i < bytes; i++)
        d[i] = (uint8_t)value;
    return dst;
}

static const uint64_t k_log_slot_va[10] = {
    0x410A248Cu, 0x410A2490u, 0x410A47A0u, 0x410A1BE4u, 0x410A1BE8u,
    0x410A4084u, 0x410A2BE8u, 0x41127250u, 0x40CE95BCu, 0x40CE9238u
};

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr64(uint8_t *p, uint64_t v)
{
    wr32(p, (uint32_t)(v & 0xFFFFFFFFULL));
    wr32(p + 4, (uint32_t)(v >> 32));
}

static void forge_crc32_tail(uint8_t *buf, uint32_t len, uint32_t target_crc)
{
    uint32_t mid = z63_ipu_crc32_update(0u, buf, len - 4u);
    uint32_t s_mid = mid ^ 0xFFFFFFFFu;
    uint32_t s = target_crc ^ 0xFFFFFFFFu;
    for (int bit = 0; bit < 32; bit++) {
        uint32_t msb = (s >> 31) & 1u;
        if (msb)
            s = ((s ^ 0xEDB88320u) << 1) | 1u;
        else
            s <<= 1;
    }
    wr32(buf + len - 4u, s_mid ^ s);
    assert(z63_ipu_crc32_update(0u, buf, len) == target_crc);
}

static uint8_t *log_map(uint64_t va, uint32_t len, int write_ok)
{
    (void)write_ok;
    for (int i = 0; i < 10; i++) {
        if (va == k_log_slot_va[i] && len == 4u)
            return &g_code[0x1000 + i * 4];
    }
    if (va >= 0x410A0000ULL && va + len <= 0x410A2000ULL)
        return &g_code[va - 0x410A0000ULL];
    if (va >= 0x41127000ULL && va + len <= 0x41128000ULL)
        return &g_code[0x1000 + 7 * 4];
    if (va >= 0x40CE9000ULL && va + len <= 0x40CEA000ULL)
        return &g_code[0x1000 + 8 * 4];
    if (va >= 0x416F1000ULL && va + len <= 0x416F2000ULL)
        return &g_cave[va - 0x416F1000ULL];
    if (va >= 0x441D4000ULL && va + len <= 0x441D6000ULL)
        return &g_eg[va - 0x441D4000ULL];
    return NULL;
}

static uint32_t log_read32(void *ctx, uint64_t va)
{
    (void)ctx;
    uint8_t *p = log_map(va, 4u, 0);
    return p ? rd32(p) : 0u;
}

static int32_t log_patch32(void *ctx, uint64_t va, uint32_t insn)
{
    (void)ctx;
    uint8_t *p = log_map(va, 4u, 1);
    if (!p)
        return -1;
    wr32(p, insn);
    return 0;
}

static int32_t log_patch_block(void *ctx, uint64_t va, const void *bytes, uint32_t len)
{
    (void)ctx;
    uint8_t *p = log_map(va, len, 1);
    if (!p)
        return -1;
    memcpy(p, bytes, len);
    return 0;
}

static void *map_ptr(mock_env_t *env, uint64_t va, uint32_t len, int write_ok)
{
    if (va >= MOCK_POOL_BASE && va <= MOCK_POOL_BASE + MOCK_POOL_SIZE &&
        len <= (MOCK_POOL_BASE + MOCK_POOL_SIZE) - va)
        return env->pool + (va - MOCK_POOL_BASE);
    if (!write_ok && va >= MOCK_ROM_BASE && va <= MOCK_ROM_END &&
        len <= MOCK_ROM_END - va)
        return env->rom + (va - MOCK_ROM_BASE);
    if (!write_ok && va == Z63_VA_IPU_POOL_BASE_PTR && len == 8u)
        return (uint8_t *)&env->pool_base_reg;
    if (!write_ok && va == Z63_VA_IPU_DESC_PTR && len == 8u)
        return (uint8_t *)&env->desc_ptr_reg;
    if (!write_ok && va == Z63_VA_IPU_LOAD_COUNT && len == 4u)
        return (uint8_t *)&env->load_cnt_reg;
    return NULL;
}

static uint64_t env_read_u64(void *ctx, uint64_t va)
{
    mock_env_t *env = (mock_env_t *)ctx;
    if (va == Z63_VA_IPU_POOL_BASE_PTR) return env->pool_base_reg;
    if (va == Z63_VA_IPU_DESC_PTR) return env->desc_ptr_reg;
    uint8_t *p = map_ptr(env, va, 8u, 0);
    assert(p != NULL);
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

static uint32_t env_read_u32(void *ctx, uint64_t va)
{
    mock_env_t *env = (mock_env_t *)ctx;
    if (va == Z63_VA_IPU_LOAD_COUNT) return env->load_cnt_reg;
    uint8_t *p = map_ptr(env, va, 4u, 0);
    assert(p != NULL);
    return rd32(p);
}

static void env_read_bytes(void *ctx, uint64_t va, void *dst, uint32_t len)
{
    mock_env_t *env = (mock_env_t *)ctx;
    uint8_t *p = map_ptr(env, va, len, 0);
    assert(p != NULL);
    memcpy(dst, p, len);
}

static void env_write_bytes(void *ctx, uint64_t va, const void *src, uint32_t len)
{
    mock_env_t *env = (mock_env_t *)ctx;
    uint8_t *p = map_ptr(env, va, len, 1);
    assert(p != NULL);
    memcpy(p, src, len);
}

static void env_dcache_clean(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    (void)va;
    (void)len;
}

static int env_mtx_trylock(void *ctx)
{
    mock_env_t *env = (mock_env_t *)ctx;
    if (env->force_lock_busy)
        return 0;
    env->lock_ok_calls++;
    return 1;
}

static void env_mtx_unlock(void *ctx)
{
    mock_env_t *env = (mock_env_t *)ctx;
    env->unlock_calls++;
}

static void env_sleep_ms(void *ctx, uint32_t ms)
{
    (void)ctx;
    (void)ms;
}

static int env_fs_open(void *ctx, const char *path)
{
    mock_env_t *env = (mock_env_t *)ctx;
    for (uint32_t i = 0; i < env->nfiles; i++) {
        if (strcmp(env->files[i].path, path) == 0) {
            env->files[i].open = 1;
            env->files[i].pos = 0;
            return (int)i;
        }
    }
    return -1;
}

static int env_fs_size(void *ctx, int fd, uint32_t *bytes)
{
    mock_env_t *env = (mock_env_t *)ctx;
    if (fd < 0 || fd >= (int)env->nfiles || !env->files[fd].open)
        return -1;
    *bytes = env->files[fd].size;
    return 0;
}

static int env_fs_seek_set(void *ctx, int fd, uint32_t off)
{
    mock_env_t *env = (mock_env_t *)ctx;
    if (fd < 0 || fd >= (int)env->nfiles || !env->files[fd].open)
        return -1;
    if (off > env->files[fd].size)
        return -1;
    env->files[fd].pos = off;
    return 0;
}

static int64_t env_fs_seek_end(void *ctx, int fd)
{
    uint32_t size = 0;
    if (env_fs_size(ctx, fd, &size) != 0)
        return -1;
    mock_env_t *env = (mock_env_t *)ctx;
    env->files[fd].pos = size;
    return (int64_t)size;
}

static int env_fs_read(void *ctx, int fd, void *buf, uint32_t len)
{
    mock_env_t *env = (mock_env_t *)ctx;
    if (fd < 0 || fd >= (int)env->nfiles || !env->files[fd].open)
        return -1;
    mock_file_t *f = &env->files[fd];
    uint32_t avail = f->size - f->pos;
    uint32_t take = len < avail ? len : avail;
    memcpy(buf, f->data + f->pos, take);
    f->pos += take;
    return (int)take;
}

static void env_fs_close(void *ctx, int fd)
{
    mock_env_t *env = (mock_env_t *)ctx;
    if (fd >= 0 && fd < (int)env->nfiles)
        env->files[fd].open = 0;
}

static void *env_alloc(void *ctx, uint32_t bytes)
{
    (void)ctx;
    return malloc(bytes);
}

static void env_free(void *ctx, void *ptr)
{
    (void)ctx;
    free(ptr);
}

static void font_inv(void *addr, uint32_t len)
{
    (void)addr;
    (void)len;
}

static void font_clean(void *addr, uint32_t len)
{
    (void)addr;
    (void)len;
}

static void font_barrier(void)
{
}

static int selftest_on(void)
{
    return g_selftest;
}

static int mtx_hold(void)
{
    g_env.force_lock_busy = 1;
    return 1;
}

static void mtx_release(void)
{
    g_env.force_lock_busy = 0;
}

static const struct {
    uint32_t id;
    uint32_t pool_rel;
    uint32_t span;
    uint64_t rom_va;
    uint32_t hoff;
    uint32_t plen;
} k_layout[10] = {
    {700u, 0x000000u, 0x140000u, Z63_VA_PCNNP_700, 0xF0u, 0x13D9ECu},
    {710u, 0x140000u, 0x030000u, 0x423A0000ULL, 0x90u, 0x022FE4u},
    {720u, 0x170000u, 0x050000u, 0x423D0000ULL, 0x90u, 0x03CD24u},
    {740u, 0x1C0000u, 0x120000u, Z63_VA_PCNNP_740, 0xB0u, 0x11C944u},
    {750u, 0x2E0000u, 0x120000u, Z63_VA_PCNNP_750, 0xB0u, 0x113E7Eu},
    {760u, 0x400000u, 0x100000u, 0x42960000ULL, 0x90u, 0x0C5E3Au},
    {1100u, 0x500000u, 0x030000u, 0u, 0x90u, 0x02053Cu},
    {1104u, 0x530000u, 0x030000u, 0u, 0x90u, 0x022EA8u},
    {744u, 0x560000u, 0x180000u, Z63_VA_PCNNP_744, 0xB0u, 0x178E2Eu},
    {754u, 0x6E0000u, 0x180000u, Z63_VA_PCNNP_754, 0xB0u, 0x1781C6u},
};

static uint32_t add_vfile(const char *path, const uint8_t *data, uint32_t size)
{
    assert(g_env.nfiles < MAX_VFILES);
    uint32_t idx = g_env.nfiles++;
    snprintf(g_env.files[idx].path, sizeof(g_env.files[idx].path), "%s", path);
    g_env.files[idx].data = (uint8_t *)malloc(size);
    assert(g_env.files[idx].data != NULL);
    memcpy(g_env.files[idx].data, data, size);
    g_env.files[idx].size = size;
    return idx;
}

static void set_airplane_span(uint32_t span)
{
    uint8_t *tbl = g_env.pool + (MOCK_TBL_VA - MOCK_POOL_BASE);
    for (uint32_t i = 0u; i < 10u; ++i) {
        if (rd32(tbl + i * 16u) == 754u) {
            wr32(tbl + i * 16u + 0x0Cu, span);
            return;
        }
    }
    assert(0);
}

static void setup_model(void)
{
    memset(&g_env, 0, sizeof(g_env));
    g_env.pool = (uint8_t *)calloc(1u, MOCK_POOL_SIZE);
    g_env.rom = (uint8_t *)calloc(1u, MOCK_ROM_SIZE);
    assert(g_env.pool && g_env.rom);
    g_env.pool_base_reg = MOCK_POOL_BASE;
    g_env.desc_ptr_reg = MOCK_DESC_VA;
    g_env.load_cnt_reg = Z63_IPU_MIN_LOAD_COUNT;

    uint8_t *desc = g_env.pool + (MOCK_DESC_VA - MOCK_POOL_BASE);
    wr64(desc + 0x78u, MOCK_TBL_VA);
    wr32(desc + 0x80u, MOCK_PCNNP_OFF);
    wr32(desc + 0x88u, 10u);
    wr32(desc + 0x98u, MOCK_PCNNP_OFF + MOCK_SPAN_TOTAL);
    uint8_t *tbl = g_env.pool + (MOCK_TBL_VA - MOCK_POOL_BASE);
    for (int i = 0; i < 10; i++) {
        wr32(tbl + i * 16 + 0x0u, k_layout[i].id);
        wr32(tbl + i * 16 + 0x4u, 0u);
        wr32(tbl + i * 16 + 0x8u, k_layout[i].pool_rel);
        wr32(tbl + i * 16 + 0xCu, k_layout[i].span);
        uint8_t *ram_slot = g_env.pool + MOCK_PCNNP_OFF + k_layout[i].pool_rel;
        memcpy(ram_slot, "PCNNP\0\0\0", 8u);
        wr32(ram_slot + 0x08u, 72u);
        wr32(ram_slot + 0x18u, k_layout[i].hoff);
        wr32(ram_slot + 0x20u, k_layout[i].plen);
        if (k_layout[i].rom_va >= MOCK_ROM_BASE &&
            k_layout[i].rom_va + k_layout[i].hoff + k_layout[i].plen <= MOCK_ROM_END) {
            uint8_t *rom_slot = g_env.rom + (k_layout[i].rom_va - MOCK_ROM_BASE);
            memcpy(rom_slot, "PCNNP\0\0\0", 8u);
            wr32(rom_slot + 0x08u, 72u);
            wr32(rom_slot + 0x18u, k_layout[i].hoff);
            wr32(rom_slot + 0x20u, k_layout[i].plen);
            uint8_t *rp = rom_slot + k_layout[i].hoff;
            for (uint32_t k = 0; k < k_layout[i].plen; k++)
                rp[k] = (uint8_t)((k * 131u + k_layout[i].id) & 0xFFu);
            for (int s = 0; s < (int)Z63_IPU_SLOT_COUNT; s++) {
                const z63_ipu_spec_t *sp = z63_ipu_get_spec((z63_ipu_slot_t)s);
                if (sp->model_id == k_layout[i].id) {
                    forge_crc32_tail(rp, k_layout[i].plen, sp->stock_crc32);
                    break;
                }
            }
            memcpy(ram_slot + k_layout[i].hoff, rp, k_layout[i].plen);
        }
    }
    /* Start with an overlong airplane span for the boundary checks. */
    set_airplane_span(0x02000000u);
}

static void add_model_file(void)
{
    const z63_ipu_spec_t *spec = z63_ipu_get_spec(Z63_IPU_SLOT_BIRD);
    uint32_t total = Z63_IPU_Z8M1_HDR_BYTES + spec->plen;
    uint8_t *buf = (uint8_t *)calloc(1u, total);
    assert(buf != NULL);
    const uint8_t *stock_cmd = g_env.rom + (spec->stock_va - MOCK_ROM_BASE) + spec->hoff;
    uint8_t *pay = buf + Z63_IPU_Z8M1_HDR_BYTES;
    memcpy(pay, stock_cmd, Z63_IPU_CMD_HEAD_BYTES);
    for (uint32_t k = Z63_IPU_CMD_HEAD_BYTES; k < spec->plen; k++)
        pay[k] = (uint8_t)((k * 29u + 0x5Au) & 0xFFu);
    forge_crc32_tail(pay, spec->plen, spec->opt_crc32);
    wr32(buf + 0x00u, Z63_IPU_Z8M1_MAGIC);
    wr32(buf + 0x04u, Z63_IPU_Z8M1_VERSION);
    wr32(buf + 0x08u, (uint32_t)Z63_IPU_SLOT_BIRD);
    wr32(buf + 0x10u, spec->plen);
    wr32(buf + 0x14u, z63_ipu_crc32_update(0u, pay, spec->plen));
    wr32(buf + 0x1Cu, spec->hoff);
    wr32(buf + 0x20u, 2u);
    wr32(buf + 0x3Cu, z63_ipu_crc32_update(0u, buf, 0x3Cu));
    (void)add_vfile("A:\\FENESTRA\\MODELS\\TEST744.BIN", buf, total);
    free(buf);
}

static void add_variant_file(const char *path, z63_ipu_slot_t slot,
                             uint32_t version, uint32_t target_crc, uint8_t seed)
{
    const z63_ipu_spec_t *spec = z63_ipu_get_spec(slot);
    assert(spec != NULL);
    uint32_t total = Z63_IPU_Z8M1_HDR_BYTES + spec->plen;
    uint8_t *buf = (uint8_t *)calloc(1u, total);
    assert(buf != NULL);
    const uint8_t *stock_cmd = g_env.rom +
        (spec->stock_va - MOCK_ROM_BASE) + spec->hoff;
    uint8_t *pay = buf + Z63_IPU_Z8M1_HDR_BYTES;
    memcpy(pay, stock_cmd, Z63_IPU_CMD_HEAD_BYTES);
    for (uint32_t k = Z63_IPU_CMD_HEAD_BYTES; k < spec->plen; k++)
        pay[k] = (uint8_t)((k * 37u + seed) & 0xFFu);
    forge_crc32_tail(pay, spec->plen, target_crc);
    wr32(buf + 0x00u, Z63_IPU_Z8M1_MAGIC);
    wr32(buf + 0x04u, Z63_IPU_Z8M1_VERSION);
    wr32(buf + 0x08u, (uint32_t)slot);
    wr32(buf + 0x10u, spec->plen);
    wr32(buf + 0x14u, z63_ipu_crc32_update(0u, pay, spec->plen));
    wr32(buf + 0x1Cu, spec->hoff);
    wr32(buf + 0x20u, version);
    wr32(buf + 0x3Cu, z63_ipu_crc32_update(0u, buf, 0x3Cu));
    (void)add_vfile(path, buf, total);
    free(buf);
}

void *fx_card_boot_allocate(void *ctx, uint32_t bytes)
{
    (void)ctx;
    return calloc(1u, bytes ? bytes : 1u);
}

void fx_card_boot_release(void *ctx, void *ptr)
{
    (void)ctx;
    free(ptr);
}

typedef struct {
    FxNativePage page;
    FxNativeDescriptor desc;
    FxNativeRow rows[7];
    uintptr_t events[7];
    FxNativeEvent handlers[7][20];
    uint8_t header[0x110];
    uintptr_t callbacks[5];
} TestAfPage;

static TestAfPage g_af_pages[4];
static const uint32_t k_af_page_ids[4] = { 0x92u, 0x266u, 0x169u, 0x16au };
static const uint32_t k_af_texts[7] = {
    1796u, 1797u, 1798u, 2180u, 1799u, 2181u, 1800u
};
static const uint32_t k_af_rids[4][7] = {
    { 0x2d7fu, 0x2d80u, 0x2d81u, 0x2e75u, 0x2d82u, 0x2e76u, 0x2d83u },
    { 0x355au, 0x355bu, 0x355cu, 0x355du, 0x355eu, 0x355fu, 0x3560u },
    { 0x316fu, 0x3170u, 0u, 0u, 0u, 0u, 0u },
    { 0x3169u, 0x316au, 0x316bu, 0x31e3u, 0x316cu, 0x31e4u, 0x316du },
};

static uint32_t g_stock_page_seen, g_stock_subject_seen, g_stock_calls;

uint32_t fx_test_z63_ai_stock_subject(uint32_t page_id, uint32_t subject)
{
    g_stock_page_seen = page_id;
    g_stock_subject_seen = subject;
    g_stock_calls++;
    return 1u;
}

static void init_af_pages(void)
{
    memset(g_af_pages, 0, sizeof(g_af_pages));
    for (uint32_t k = 0u; k < 4u; ++k) {
        TestAfPage *p = &g_af_pages[k];
        uint32_t count = k == 2u ? 2u : 7u;
        p->page.identity = (k_af_page_ids[k] << 16) | 2u;
        p->page.descriptor = (uintptr_t)&p->desc;
        p->page.callbacks = (uintptr_t)p->callbacks;
        p->desc.flags = 0x80001000u;
        p->desc.header = (uintptr_t)p->header;
        p->desc.rows = (uintptr_t)p->rows;
        p->desc.events = (uintptr_t)p->events;
        p->desc.count = (uint16_t)count;
        for (uint32_t i = 0u; i < count; ++i) {
            p->rows[i].word[0] = k == 2u ? (i == 0u ? 1817u : 1818u)
                                         : k_af_texts[i];
            p->rows[i].word[2] = 0xffffu;
            p->rows[i].word[4] = 0x101001u;
            p->rows[i].word[6] = k_af_rids[k][i];
        }
        for (uint32_t i = 0u; i < 7u; ++i) {
            uint64_t next = k == 3u ? 0x714u : 0x713u;
            p->handlers[i][5].event = 0x2b3u;
            p->handlers[i][5].callback = 1u;
            p->handlers[i][5].next = next;
            p->handlers[i][6].event = 0x2b8u;
            p->handlers[i][6].callback = 1u;
            p->handlers[i][6].next = next;
            p->handlers[i][11].event = 0x2dbu;
            p->handlers[i][11].callback = 1u;
            p->handlers[i][11].next = next;
            p->handlers[i][14].event = 0x3f2u;
            p->events[i] = (uintptr_t)p->handlers[i];
        }
        for (uint32_t i = 0u; i < 5u; ++i)
            p->callbacks[i] = (uintptr_t)1u;
    }
}

FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id)
{
    (void)group;
    for (uint32_t k = 0u; k < 4u; ++k)
        if (k_af_page_ids[k] == id)
            return &g_af_pages[k].page;
    return 0;
}

static uintptr_t event_cb(const FxNativeEvent *events, uint32_t wanted,
                          uint64_t *out_next)
{
    for (uint32_t i = 0u; i < 20u; ++i) {
        if (((uint32_t)events[i].event & 0xffffu) == wanted) {
            if (out_next)
                *out_next = events[i].next;
            return (uintptr_t)events[i].callback;
        }
    }
    return (uintptr_t)0u;
}

static void test_ai_models(void)
{
    z63_assets_backend_t *b = fx_z63_assets_backend(&g_port);
    assert(b != NULL);
    uint32_t crc = 0u;
    g_port.fenestra_master_on = 1u;
    g_port.fenestra_gate_enforced = 0u;
    g_port.fenestra_allowed_fn = 0;
    fx_z63_ai_reset(&g_port);
    assert(fx_z63_ai_allowed(&g_port) == 1);
    assert(fx_z63_ai_subject_slot(FX_Z63_AI_PEOPLE) == (int)Z63_IPU_SLOT_PEOPLE);
    assert(fx_z63_ai_subject_slot(FX_Z63_AI_BIRD) == (int)Z63_IPU_SLOT_BIRD);
    assert(fx_z63_ai_subject_slot(FX_Z63_AI_AUTO) == -1);
    assert(fx_z63_ai_subject_slot(FX_Z63_AI_OFF) == -1);

    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_STOCK);
    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_BIRD) == FX_OK);
    assert(fx_z63_ai_variant(&g_port, Z63_IPU_SLOT_BIRD) ==
           Z63_IPU_VARIANT_STOCK);

    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_BIRD,
                                    Z63_IPU_VARIANT_BIRD_V4) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_BIRD_V4);
    assert(crc == z63_ipu_get_spec(Z63_IPU_SLOT_BIRD)->v4_crc32);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_BIRD,
                                    Z63_IPU_VARIANT_BIRD_V3_CAL) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_BIRD_V3_CAL);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_BIRD,
                                    Z63_IPU_VARIANT_BIRD_V3) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_BIRD_V3);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_BIRD,
                                    Z63_IPU_VARIANT_BIRD_V2) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_BIRD_V2);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_BIRD,
                                    Z63_IPU_VARIANT_STOCK) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_STOCK);

    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_BIRD,
                                    Z63_IPU_VARIANT_BIRD_V4) == FX_OK);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_PEOPLE,
                                    Z63_IPU_VARIANT_OPT) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_PEOPLE, &crc) ==
           Z63_IPU_STATE_STOCK);
    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_PEOPLE) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_STOCK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_PEOPLE, &crc) ==
           Z63_IPU_STATE_OPT);
    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_AUTO) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_PEOPLE, &crc) ==
           Z63_IPU_STATE_STOCK);

    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_BIRD,
                                    Z63_IPU_VARIANT_OPT) == FX_ARGUMENT);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_AIRPLANE,
                                    Z63_IPU_VARIANT_STOCK) == FX_OK);
    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_AIRPLANE) == FX_OK);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_AIRPLANE,
                                    Z63_IPU_VARIANT_OPT) == FX_CAPABILITY);
    assert(fx_z63_ai_variant(&g_port, Z63_IPU_SLOT_AIRPLANE) ==
           Z63_IPU_VARIANT_STOCK);
    assert(z63_ipu_resolve_slot(&b->model, Z63_IPU_SLOT_AIRPLANE, 0) ==
           Z63_IPU_ERR_SLOT_RANGE);
    uint8_t *desc = g_env.pool + (MOCK_DESC_VA - MOCK_POOL_BASE);
    wr32(desc + 0x98u, Z63_IPU_POOL_MAX_BYTES + 0x1000u);
    set_airplane_span(k_layout[9].span);
    assert(z63_ipu_resolve_slot(&b->model, Z63_IPU_SLOT_AIRPLANE, 0) ==
           Z63_IPU_ERR_SLOT_RANGE);
    wr32(desc + 0x98u, MOCK_PCNNP_OFF + MOCK_SPAN_TOTAL);
    uint64_t air_slot_va = 0u;
    assert(z63_ipu_resolve_slot(&b->model, Z63_IPU_SLOT_AIRPLANE,
                                &air_slot_va) == Z63_IPU_OK);
    assert(air_slot_va == MOCK_POOL_BASE + MOCK_PCNNP_OFF + 0x6E0000u);
    assert(air_slot_va + 0x180000u ==
           MOCK_POOL_BASE + Z63_IPU_POOL_MAX_BYTES);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_AIRPLANE,
                                    Z63_IPU_VARIANT_OPT) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_AIRPLANE, &crc) ==
           Z63_IPU_STATE_OPT);
    assert(crc == z63_ipu_get_spec(Z63_IPU_SLOT_AIRPLANE)->opt_crc32);
    assert(fx_z63_ai_variant(&g_port, Z63_IPU_SLOT_AIRPLANE) ==
           Z63_IPU_VARIANT_OPT);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_AIRPLANE,
                                    Z63_IPU_VARIANT_STOCK) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_AIRPLANE, &crc) ==
           Z63_IPU_STATE_STOCK);
    assert(z63_ipu_apply_variant_file(
               &b->model, Z63_IPU_SLOT_BIRD, Z63_IPU_VARIANT_BIRD_V3,
               "A:\\FENESTRA\\MODELS\\PCNNP744_V4.BIN") == Z63_IPU_ERR_BAD_HDR);
    assert(z63_ipu_apply_variant_file(
               &b->model, Z63_IPU_SLOT_BIRD, Z63_IPU_VARIANT_BIRD_V3,
               "A:\\FENESTRA\\MODELS\\PCNNP744_V3_CAL.BIN") == Z63_IPU_ERR_BAD_CRC);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_STOCK);

    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_AIRPLANE) == FX_OK);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_AIRPLANE,
                                    Z63_IPU_VARIANT_OPT) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_AIRPLANE, &crc) ==
           Z63_IPU_STATE_OPT);
    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_BIRD) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_AIRPLANE, &crc) ==
           Z63_IPU_STATE_STOCK);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_BIRD,
                                    Z63_IPU_VARIANT_BIRD_V4) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_BIRD_V4);
    g_port.fenestra_master_on = 0u;
    assert(fx_z63_ai_allowed(&g_port) == 0);
    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_BIRD) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_STOCK);
    fx_z63_ai_reset(&g_port);
    g_port.fenestra_master_on = 1u;
    printf("  [OK] C6 YCX81 variants, 754 pool round-trip, fail-closed\n");
}

static void test_ai_menu(void)
{
    z63_assets_backend_t *b = fx_z63_assets_backend(&g_port);
    uint32_t crc = 0u;
    FxZ63AiMenu *menu = 0;
    g_port.fenestra_master_on = 1u;
    g_port.fenestra_gate_enforced = 0u;
    g_port.fenestra_allowed_fn = 0;
    fx_z63_ai_reset(&g_port);
    init_af_pages();
    g_stock_calls = 0u;

    FxNativePage *photo = fx_z63_ai_menu_page(&menu, &g_port, 0x92u);
    assert(photo && photo->identity == 0x920002u);
    FxNativeDescriptor *pd = (FxNativeDescriptor *)(uintptr_t)photo->descriptor;
    assert(pd->count == 8u);
    FxNativeRow *prows = (FxNativeRow *)(uintptr_t)pd->rows;
    assert(prows[7].word[0] == FX_Z63_AI_TEXT_ROW);
    assert(prows[7].word[6] == FX_Z63_AI_ROW_ID);
    assert((prows[7].word[4] & 0x40u) != 0u);
    uintptr_t *pevs = (uintptr_t *)(uintptr_t)pd->events;
    uint64_t next = 0u;
    assert(event_cb((const FxNativeEvent *)(uintptr_t)pevs[7], 0x2b3u,
                    &next) != 0u);
    assert(next == FX_Z63_AI_MODEL_PAGE);
    uint32_t (*person_cb)(void *) = (uint32_t (*)(void *))
        event_cb((const FxNativeEvent *)(uintptr_t)pevs[1], 0x2b3u, &next);
    assert(person_cb != 0 && next == 0x713u);
    assert(person_cb(0) == 1u);
    assert(g_stock_page_seen == 0x92u &&
           g_stock_subject_seen == FX_Z63_AI_PEOPLE);
    assert(g_stock_calls == 1u);
    assert(fx_z63_ai_subject(&g_port) == FX_Z63_AI_PEOPLE);

    FxNativePage *imenu = fx_z63_ai_menu_page(&menu, &g_port, 0x266u);
    assert(imenu);
    assert(((FxNativeDescriptor *)(uintptr_t)imenu->descriptor)->count == 8u);
    FxNativePage *v169 = fx_z63_ai_menu_page(&menu, &g_port, 0x169u);
    assert(v169);
    assert(((FxNativeDescriptor *)(uintptr_t)v169->descriptor)->count == 3u);
    FxNativePage *v16a = fx_z63_ai_menu_page(&menu, &g_port, 0x16au);
    assert(v16a);
    FxNativeDescriptor *vd = (FxNativeDescriptor *)(uintptr_t)v16a->descriptor;
    assert(vd->count == 8u);
    uintptr_t *vevs = (uintptr_t *)(uintptr_t)vd->events;
    uint32_t (*bird_cb)(void *) = (uint32_t (*)(void *))
        event_cb((const FxNativeEvent *)(uintptr_t)vevs[3], 0x2b3u, &next);
    assert(bird_cb != 0 && next == 0x714u);
    assert(bird_cb(0) == 1u);
    assert(g_stock_page_seen == 0x16au &&
           g_stock_subject_seen == FX_Z63_AI_BIRD);
    assert(g_stock_calls == 2u);
    assert(fx_z63_ai_subject(&g_port) == FX_Z63_AI_BIRD);

    FxNativePage *m = fx_z63_ai_menu_page(&menu, &g_port,
                                          FX_Z63_AI_MODEL_PAGE);
    assert(m && m->identity == ((FX_Z63_AI_MODEL_PAGE << 16) | 2u));
    FxNativeDescriptor *md = (FxNativeDescriptor *)(uintptr_t)m->descriptor;
    assert(md->count == 5u);
    FxNativeRow *mrows = (FxNativeRow *)(uintptr_t)md->rows;
    assert(mrows[0].word[0] == FX_Z63_AI_TEXT_STOCK);
    assert(mrows[1].word[0] == FX_Z63_AI_TEXT_BIRD_V2);
    assert(mrows[2].word[0] == FX_Z63_AI_TEXT_BIRD_V3);
    assert(mrows[3].word[0] == FX_Z63_AI_TEXT_BIRD_V3_CAL);
    assert(mrows[4].word[0] == FX_Z63_AI_TEXT_BIRD_V4);
    uintptr_t *mevs = (uintptr_t *)(uintptr_t)md->events;
    uint32_t (*v4_cb)(void *) = (uint32_t (*)(void *))
        event_cb((const FxNativeEvent *)(uintptr_t)mevs[4], 0x2b3u, &next);
    assert(v4_cb != 0 && next == 0x712u && v4_cb(0) == 1u);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_BIRD_V4);

    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_PEOPLE) == FX_OK);
    m = fx_z63_ai_menu_page(&menu, &g_port, FX_Z63_AI_MODEL_PAGE);
    md = (FxNativeDescriptor *)(uintptr_t)m->descriptor;
    assert(md->count == 2u);
    mrows = (FxNativeRow *)(uintptr_t)md->rows;
    assert(mrows[0].word[0] == FX_Z63_AI_TEXT_STOCK);
    assert(mrows[1].word[0] == FX_Z63_AI_TEXT_OPT);
    mevs = (uintptr_t *)(uintptr_t)md->events;
    uint32_t (*opt_cb)(void *) = (uint32_t (*)(void *))
        event_cb((const FxNativeEvent *)(uintptr_t)mevs[1], 0x2b3u, &next);
    assert(opt_cb != 0 && next == 0x712u && opt_cb(0) == 1u);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_PEOPLE, &crc) ==
           Z63_IPU_STATE_OPT);

    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_AIRPLANE) == FX_OK);
    m = fx_z63_ai_menu_page(&menu, &g_port, FX_Z63_AI_MODEL_PAGE);
    md = (FxNativeDescriptor *)(uintptr_t)m->descriptor;
    assert(md->count == 3u);
    mrows = (FxNativeRow *)(uintptr_t)md->rows;
    assert(mrows[0].word[0] == FX_Z63_AI_TEXT_STOCK);
    assert(mrows[1].word[0] == FX_Z63_AI_TEXT_OPT);
    assert(mrows[2].word[0] == FX_Z63_AI_TEXT_BACK);
    mevs = (uintptr_t *)(uintptr_t)md->events;
    uint32_t (*air_opt_cb)(void *) = (uint32_t (*)(void *))
        event_cb((const FxNativeEvent *)(uintptr_t)mevs[1], 0x2b3u, &next);
    assert(air_opt_cb != 0 && next == 0x712u && air_opt_cb(0) == 1u);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_AIRPLANE, &crc) ==
           Z63_IPU_STATE_OPT);
    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_BIRD) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_AIRPLANE, &crc) ==
           Z63_IPU_STATE_STOCK);

    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_AUTO) == FX_OK);
    m = fx_z63_ai_menu_page(&menu, &g_port, FX_Z63_AI_MODEL_PAGE);
    assert(((FxNativeDescriptor *)(uintptr_t)m->descriptor)->count == 1u);

    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_BIRD) == FX_OK);
    assert(fx_z63_ai_select_variant(&g_port, Z63_IPU_SLOT_BIRD,
                                    Z63_IPU_VARIANT_BIRD_V4) == FX_OK);
    g_port.fenestra_master_on = 0u;
    assert(fx_z63_ai_menu_page(&menu, &g_port, 0x92u) == 0);
    assert(fx_z63_ai_menu_page(&menu, &g_port, FX_Z63_AI_MODEL_PAGE) == 0);
    assert(fx_z63_ai_select_subject(&g_port, FX_Z63_AI_BIRD) == FX_OK);
    assert(z63_ipu_detect_slot(&b->model, Z63_IPU_SLOT_BIRD, &crc) ==
           Z63_IPU_STATE_STOCK);
    g_port.fenestra_master_on = 1u;
    fx_z63_ai_reset(&g_port);
    free(menu);
    printf("  [OK] native photo/video/i-menu AF model version pages\n");
}

static uint32_t make_hif(uint8_t *buf)
{
    memset(buf, 0, 256u);
    buf[0] = 'h'; buf[1] = 'i'; buf[2] = 'f'; buf[3] = 1u;
    buf[6] = 0u; buf[7] = 0u;
    wr32(buf + 0x28u, 52u);
    wr32(buf + 0x2Cu, 80u);
    wr32(buf + 0x30u, 160u);
    buf[52] = 2u; buf[53] = 0u;
    buf[80] = 1u; buf[81] = 0u;
    buf[88] = 1u; buf[89] = 0u;
    return 256u;
}

void fx_test_z63_assets_backend(z63_assets_backend_t *b)
{
    memset(b, 0, sizeof(*b));
    b->log.read32 = log_read32;
    b->log.patch32 = log_patch32;
    b->log.patch_block = log_patch_block;
    b->log.ctx = NULL;

    b->font.ptrs_slot = &g_ptrs_slot;
    b->font.sizes_slot = &g_sizes_slot;
    b->font.stock_ptrs_va = (uint64_t)(uintptr_t)g_stock_ptrs;
    b->font.stock_sizes_va = (uint64_t)(uintptr_t)g_stock_sizes;
    b->font.cache = &g_cache;
    b->font.fs_open = env_fs_open;
    b->font.fs_seek_end = env_fs_seek_end;
    b->font.fs_seek_set = env_fs_seek_set;
    b->font.fs_read = env_fs_read;
    b->font.fs_close = env_fs_close;
    b->font.alloc_persist = env_alloc;
    b->font.free_persist = env_free;
    b->font.alloc_dma_tmp = env_alloc;
    b->font.free_dma_tmp = env_free;
    b->font.dcache_inv_pre = font_inv;
    b->font.dcache_inv_post = font_clean;
    b->font.dcache_clean = font_clean;
    b->font.mem_barrier = font_barrier;
    b->font.ctx = &g_env;

    b->model.pool_base_ptr_va = Z63_VA_IPU_POOL_BASE_PTR;
    b->model.desc_ptr_va = Z63_VA_IPU_DESC_PTR;
    b->model.load_cnt_va = Z63_VA_IPU_LOAD_COUNT;
    b->model.pool_lo = Z63_IPU_POOL_LO;
    b->model.pool_hi = Z63_IPU_POOL_HI;
    b->model.pool_bytes = Z63_IPU_POOL_MAX_BYTES;
    b->model.read_u64 = env_read_u64;
    b->model.read_u32 = env_read_u32;
    b->model.read_bytes = env_read_bytes;
    b->model.write_bytes = env_write_bytes;
    b->model.dcache_clean = env_dcache_clean;
    b->model.mtx_trylock = env_mtx_trylock;
    b->model.mtx_unlock = env_mtx_unlock;
    b->model.sleep_ms = env_sleep_ms;
    b->model.fs_open = env_fs_open;
    b->model.fs_seek_set = env_fs_seek_set;
    b->model.fs_read = env_fs_read;
    b->model.fs_close = env_fs_close;
    b->model.alloc_tmp = env_alloc;
    b->model.free_tmp = env_free;
    b->model.ctx = &g_env;

    b->files.open = env_fs_open;
    b->files.size = env_fs_size;
    b->files.seek_set = env_fs_seek_set;
    b->files.read = env_fs_read;
    b->files.close = env_fs_close;
    b->files.ctx = &g_env;
    b->selftest = selftest_on;
    b->mtx_hold = mtx_hold;
    b->mtx_release = mtx_release;
    b->ctx = &g_env;
}

FxZ63PortState *fx_z63_port_state(void)
{
    return &g_port;
}

int fx_z63_port_admits_modules(void)
{
    return 1;
}

static FxResult call(uint32_t op, uint32_t group, const z63_assets_change_t *change,
                     z63_assets_state_t *state)
{
    FxServiceRequest request;
    FxServiceReply reply;
    memset(&request, 0, sizeof(request));
    memset(&reply, 0, sizeof(reply));
    request.operation = FX_S_PLATFORM;
    request.arg[0] = FX_BIND_CALL;
    request.arg[2] = op;
    request.arg[3] = group;
    if (change) {
        request.bytes = (uint32_t)sizeof(*change);
        memcpy(request.data, change, sizeof(*change));
    }
    FxResult result = fx_z63_assets_resource(FX_RESOURCE_CALL, &request, &reply);
    if (state && reply.bytes == sizeof(*state))
        memcpy(state, reply.data, sizeof(*state));
    return result;
}

static void init_assets(void)
{
    memset(&g_port, 0, sizeof(g_port));
    memset(&g_cache, 0, sizeof(g_cache));
    memset(g_stock_ptrs, 0, sizeof(g_stock_ptrs));
    memset(g_stock_sizes, 0, sizeof(g_stock_sizes));
    memset(g_code, 0, sizeof(g_code));
    memset(g_cave, 0, sizeof(g_cave));
    memset(g_eg, 0, sizeof(g_eg));
    for (int i = 0; i < 10; i++)
        wr32(&g_code[0x1000 + i * 4], k_log_slots[i]);
    uint8_t *nlog = &g_eg[0x464];
    nlog[0] = 1u; nlog[1] = 0x80u; nlog[8] = (uint8_t)'N';
    uint8_t *hlg = &g_eg[0x574];
    hlg[0] = 2u; hlg[1] = 0x80u; hlg[8] = (uint8_t)'H';
    g_stock_ptrs[Z63_FONT_FID_ZH_CN] = 0x42E99C88ULL;
    g_stock_sizes[Z63_FONT_FID_ZH_CN] = 0x1000u;
    g_ptrs_slot = (uint64_t)(uintptr_t)g_stock_ptrs;
    g_sizes_slot = (uint64_t)(uintptr_t)g_stock_sizes;
}

int main(void)
{
    init_assets();
    setup_model();
    add_model_file();
    add_variant_file("A:\\FENESTRA\\MODELS\\PCNNP700.BIN",
                     Z63_IPU_SLOT_PEOPLE, 700u,
                     z63_ipu_get_spec(Z63_IPU_SLOT_PEOPLE)->opt_crc32, 0x11u);
    add_variant_file("A:\\FENESTRA\\MODELS\\PCNNP740.BIN",
                     Z63_IPU_SLOT_ANIMAL, 740u,
                     z63_ipu_get_spec(Z63_IPU_SLOT_ANIMAL)->opt_crc32, 0x21u);
    add_variant_file("A:\\FENESTRA\\MODELS\\PCNNP750.BIN",
                     Z63_IPU_SLOT_VEHICLE, 750u,
                     z63_ipu_get_spec(Z63_IPU_SLOT_VEHICLE)->opt_crc32, 0x31u);
    add_variant_file("A:\\FENESTRA\\MODELS\\PCNNP754.BIN",
                     Z63_IPU_SLOT_AIRPLANE, 754u,
                     z63_ipu_get_spec(Z63_IPU_SLOT_AIRPLANE)->opt_crc32, 0x41u);
    add_variant_file("A:\\FENESTRA\\MODELS\\PCNNP744_V2.BIN",
                     Z63_IPU_SLOT_BIRD, 2u,
                     z63_ipu_get_spec(Z63_IPU_SLOT_BIRD)->opt_crc32, 0x23u);
    add_variant_file("A:\\FENESTRA\\MODELS\\PCNNP744_V3.BIN",
                     Z63_IPU_SLOT_BIRD, 3u,
                     z63_ipu_get_spec(Z63_IPU_SLOT_BIRD)->alt_crc32, 0x33u);
    add_variant_file("A:\\FENESTRA\\MODELS\\PCNNP744_V3_CAL.BIN",
                     Z63_IPU_SLOT_BIRD, 3u,
                     z63_ipu_get_spec(Z63_IPU_SLOT_BIRD)->v3_cal_crc32, 0x43u);
    add_variant_file("A:\\FENESTRA\\MODELS\\PCNNP744_V4.BIN",
                     Z63_IPU_SLOT_BIRD, 4u,
                     z63_ipu_get_spec(Z63_IPU_SLOT_BIRD)->v4_crc32, 0x53u);
    uint8_t hif[256];
    uint32_t hif_size = make_hif(hif);
    (void)add_vfile("A:\\FENESTRA\\FONTS\\ZH_CN.HIF", hif, hif_size);

    z63_assets_state_t state;
    z63_assets_change_t change = {0};

    assert(call(Z63_ASSETS_GET, Z63_ASSETS_LOG, NULL, &state) == FX_OK);
    assert(state.state == 0u && state.detail == 0x8001u);
    change.action = Z63_ASSETS_APPLY;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_LOG, &change, &state) == FX_OK);
    assert(state.state == 1u);
    change.action = Z63_ASSETS_RESTORE;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_LOG, &change, &state) == FX_OK);
    assert(state.state == 0u);
    z63_assets_backend_t *lb = fx_z63_assets_backend(&g_port);
    assert(lb != NULL);
    assert(z63_log_type_apply_io(&lb->log, Z63_LOG_TYPE_SLOG3) == 0);
    assert(z63_log_type_detect_io(&lb->log) == (int)Z63_LOG_TYPE_SLOG3);
    assert(z63_log3g10_detect_io(&lb->log) == -1);
    assert(z63_log_type_apply_io(&lb->log, Z63_LOG_TYPE_LOG3G10) == 0);
    assert(z63_log_type_detect_io(&lb->log) == (int)Z63_LOG_TYPE_LOG3G10);
    assert(z63_log3g10_detect_io(&lb->log) == 1);
    assert(z63_log_type_apply_io(&lb->log, Z63_LOG_TYPE_NLOG) == 0);
    assert(z63_log_type_detect_io(&lb->log) == 0);
    for (uint32_t i = 0u; i < sizeof(g_cave); ++i)
        assert(g_cave[i] == 0u);
    printf("  [OK] log tag, stock curve and cave round-trip\n");

    assert(call(Z63_ASSETS_GET, Z63_ASSETS_FONT, NULL, &state) == FX_OK);
    assert(state.state == 0u);
    change.action = Z63_ASSETS_APPLY;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_FONT, &change, &state) == FX_OK);
    assert(state.state == 1u && state.b == hif_size);
    assert(state.a != g_stock_ptrs[Z63_FONT_FID_ZH_CN]);
    change.action = Z63_ASSETS_RESTORE;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_FONT, &change, &state) == FX_OK);
    assert(state.state == 0u);
    assert(g_ptrs_slot == (uint64_t)(uintptr_t)g_stock_ptrs);
    printf("  [OK] HIF table, cache count and glyph restore\n");

    assert(fx_z63_assets_font_boot(&g_port) >= 0);
    assert(g_port.font_active == 1u);
    assert(g_ptrs_slot != (uint64_t)(uintptr_t)g_stock_ptrs);
    assert(fx_z63_assets_font_boot(&g_port) == Z63_FONT_OK_ALREADY_ACTIVE);
    assert(call(Z63_ASSETS_GET, Z63_ASSETS_FONT, NULL, &state) == FX_OK);
    assert(state.state == 1u && state.b == hif_size);
    change.action = Z63_ASSETS_RESTORE;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_FONT, &change, &state) == FX_OK);
    assert(state.state == 0u && g_port.font_active == 0u);
    printf("  [OK] boot HIF autoload, idempotence and restore\n");

    assert(call(Z63_ASSETS_GET, Z63_ASSETS_MODEL, NULL, &state) == FX_OK);
    change.action = Z63_ASSETS_APPLY;
    change.slot = Z63_IPU_SLOT_BIRD;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_MODEL, &change, &state) == FX_OK);
    assert(state.state == Z63_IPU_STATE_BIRD_V2);
    change.action = Z63_ASSETS_RESTORE;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_MODEL, &change, &state) == FX_OK);
    assert(state.state == Z63_IPU_STATE_STOCK);
    change.action = Z63_ASSETS_APPLY;
    change.slot = Z63_IPU_SLOT_AIRPLANE;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_MODEL, &change, &state) == FX_CAPABILITY);
    change.action = Z63_ASSETS_LOCK_HOLD;
    change.slot = Z63_ASSETS_SLOT_ANY;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_MODEL, &change, &state) == FX_OK);
    change.action = Z63_ASSETS_APPLY;
    change.slot = Z63_IPU_SLOT_BIRD;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_MODEL, &change, &state) == FX_BUSY);
    change.action = Z63_ASSETS_LOCK_RELEASE;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_MODEL, &change, &state) == FX_OK);
    change.action = Z63_ASSETS_UNLOAD;
    assert(call(Z63_ASSETS_SET, Z63_ASSETS_MODEL, &change, &state) == FX_OK);
    printf("  [OK] model ownership, mutex, 754 boundary and unload\n");

    g_selftest = 1;
    g_port.assets_selftest = 0u;
    memset(&g_port.assets_result, 0, sizeof(g_port.assets_result));
    assert(call(Z63_ASSETS_GET, Z63_ASSETS_LOG, NULL, &state) == FX_OK);
    assert(g_port.assets_result.magic == Z63_ASSETS_MAGIC);
    assert(g_port.assets_result.done == 2u);
    assert(g_port.assets_result.count >= 17u);
    assert(g_port.assets_result.step[0].group == Z63_ASSETS_LOG);
    assert(g_port.assets_result.step[7].group == Z63_ASSETS_MODEL);
    printf("  [OK] diagnostic self-test sequence recorded\n");

    test_ai_models();
    test_ai_menu();

    printf("test_z63_assets: PASS\n");
    return 0;
}
