#include "resources.h"
#include "wlm_read.h"
#include "z63_assets.h"
#include "h265_log3g10.h"
#include "z63_fw_addrs.h"
#include "port.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"

#define NLOG_TEMPLATE UINT64_C(0x441d4464)
#define HLG_TEMPLATE UINT64_C(0x441d4574)
#define CURVE_INDEX UINT64_C(0x441d46cc)
#define LOG_TONE_SITE UINT64_C(0x410a248c)
#define LOG_CURVE_ENTRY UINT64_C(0x41127250)
#define LOG_CAVE UINT64_C(0x416f1000)
#define LOG_CAVE_BYTES 0x800u
#define LOG_TEMPLATE_BYTES 0x110u
#define LOG_CURVE_INDEX_BYTES 0x40u
#define FONT_STYLE_CACHE UINT64_C(0x0a0342b2a0)
extern int fx_card_port_boot_aborted(void);
#define ASSET_FILE_MAX 0x00200000u
#define ASSET_FILE_CHUNK 0x00010000u
#define ASSETS_HEARTBEAT 0x41535354u

enum { ASSETS_FILE_SLOTS = 4 };

static uint32_t crc32_range(const z63_mem_io_t *io, uint64_t va, uint32_t len)
{
    uint8_t buf[64];
    uint32_t crc = 0u;
    uint32_t done = 0u;
    while (done < len) {
        uint32_t chunk = len - done;
        if (chunk > (uint32_t)sizeof(buf))
            chunk = (uint32_t)sizeof(buf);
        for (uint32_t i = 0u; i < chunk; i += 4u) {
            uint32_t w = io->read32(io->ctx, va + done + i);
            buf[i + 0u] = (uint8_t)(w & 0xffu);
            buf[i + 1u] = (uint8_t)((w >> 8) & 0xffu);
            buf[i + 2u] = (uint8_t)((w >> 16) & 0xffu);
            buf[i + 3u] = (uint8_t)((w >> 24) & 0xffu);
        }
        crc = z63_ipu_crc32_update(crc, buf, chunk);
        done += chunk;
    }
    return crc;
}

#if defined(__aarch64__)

typedef void (*fx_cache_fn_t)(void *, uint32_t);

static int code_write32(uint64_t va, uint32_t value)
{
    return fx_card_boot_code_write((uintptr_t)va, &value, 4u) == FX_OK ? 0 : -1;
}

static uint32_t log_read32(void *ctx, uint64_t va)
{
    (void)ctx;
    return *(const volatile uint32_t *)(uintptr_t)va;
}

static int32_t log_patch32(void *ctx, uint64_t va, uint32_t insn)
{
    (void)ctx;
    return code_write32(va, insn);
}

static int32_t log_patch_block(void *ctx, uint64_t va, const void *bytes, uint32_t len)
{
    (void)ctx;
    if ((va & 3ULL) != 0ULL || (len & 3u) != 0u)
        return -1;
    return fx_card_boot_code_write((uintptr_t)va, bytes, len) == FX_OK ? 0 : -1;
}

static int log_writable(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    return fx_card_boot_code_writable((uintptr_t)va, len);
}

static int file_open(void *ctx, const char *path)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || !path)
        return -1;
    int slot = -1;
    for (int i = 0; i < ASSETS_FILE_SLOTS; i++) {
        if (!port->assets_file[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0)
        return -1;
    int fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0)
        return -1;
    uint32_t limit=ASSET_FILE_MAX;
#ifdef FX_Z63_EMBEDDED
    if(!wlm_length(fd,&limit) || !limit || limit>ASSET_FILE_MAX){
        (void)fx_card_boot_close(0,fd);
        return -1;
    }
#endif
    uint8_t *data = (uint8_t *)fx_card_boot_allocate(0, limit);
    if (!data) {
        (void)fx_card_boot_close(0, fd);
        return -1;
    }
    uint32_t total = 0u;
    int ok = 1;
    while (total < limit) {
        uint32_t want = limit - total;
        uint32_t actual = 0u;
        if (want > ASSET_FILE_CHUNK)
            want = ASSET_FILE_CHUNK;
#ifdef FX_Z63_EMBEDDED
        if (fx_card_port_boot_aborted() || wlm_read(fd,data+total,want,&actual)!=0u) {
#else
        if (fx_card_boot_read_native(0, fd, data + total, want, &actual) != 0u || actual > want) {
#endif
            ok = 0;
            break;
        }
        if (actual == 0u)
            break;
        total += actual;
    }
    if(fx_card_boot_close(0,fd))ok=0;
#ifdef FX_Z63_EMBEDDED
    port->font_read_bytes=total;
    if(total!=limit)ok=0;
#endif
    if (!ok || total == 0u) {
        fx_card_boot_release(0, data);
        return -1;
    }
    port->assets_file[slot].data = data;
    port->assets_file[slot].size = total;
    port->assets_file[slot].pos = 0u;
    port->assets_file[slot].used = 1u;
    return slot;
}

static int file_size(void *ctx, int fd, uint32_t *bytes)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || fd < 0 || fd >= ASSETS_FILE_SLOTS || !port->assets_file[fd].used || !bytes)
        return -1;
    *bytes = port->assets_file[fd].size;
    return 0;
}

static int file_seek_set(void *ctx, int fd, uint32_t off)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || fd < 0 || fd >= ASSETS_FILE_SLOTS || !port->assets_file[fd].used)
        return -1;
    if (off > port->assets_file[fd].size)
        return -1;
    port->assets_file[fd].pos = off;
    return 0;
}

static int file_read(void *ctx, int fd, void *buf, uint32_t len)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || fd < 0 || fd >= ASSETS_FILE_SLOTS || !port->assets_file[fd].used || !buf)
        return -1;
    FxZ63AssetFile *f = &port->assets_file[fd];
    uint32_t avail = f->size - f->pos;
    uint32_t take = len < avail ? len : avail;
    if (take == 0u)
        return 0;
    memcpy(buf, f->data + f->pos, take);
    f->pos += take;
    return (int)take;
}

static void file_close(void *ctx, int fd)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || fd < 0 || fd >= ASSETS_FILE_SLOTS || !port->assets_file[fd].used)
        return;
    fx_card_boot_release(0, port->assets_file[fd].data);
    port->assets_file[fd].data = 0;
    port->assets_file[fd].size = 0u;
    port->assets_file[fd].pos = 0u;
    port->assets_file[fd].used = 0u;
}

static int64_t font_seek_end(void *ctx, int fd)
{
    uint32_t size = 0u;
    if (file_size(ctx, fd, &size) != 0)
        return -1;
    (void)file_seek_set(ctx, fd, size);
    return (int64_t)size;
}

static void *asset_alloc(void *ctx, uint32_t bytes)
{
    (void)ctx;
    return fx_card_boot_allocate(0, bytes);
}

static void asset_free(void *ctx, void *ptr)
{
    (void)ctx;
    fx_card_boot_release(0, ptr);
}

static void font_inv(void *addr, uint32_t len)
{
    ((fx_cache_fn_t)(uintptr_t)0x40d32254)(addr, len);
}

static void font_clean(void *addr, uint32_t len)
{
    ((fx_cache_fn_t)(uintptr_t)0x40d322dc)(addr, len);
}

static uint64_t model_read_u64(void *ctx, uint64_t va)
{
    (void)ctx;
    return *(const volatile uint64_t *)(uintptr_t)va;
}

static uint32_t model_read_u32(void *ctx, uint64_t va)
{
    (void)ctx;
    return *(const volatile uint32_t *)(uintptr_t)va;
}

static void model_read_bytes(void *ctx, uint64_t va, void *dst, uint32_t len)
{
    (void)ctx;
    const volatile uint8_t *src = (const volatile uint8_t *)(uintptr_t)va;
    uint8_t *out = (uint8_t *)dst;
    for (uint32_t i = 0u; i < len; i++)
        out[i] = src[i];
}

static void model_write_bytes(void *ctx, uint64_t va, const void *src, uint32_t len)
{
    (void)ctx;
    volatile uint8_t *dst = (volatile uint8_t *)(uintptr_t)va;
    const uint8_t *in = (const uint8_t *)src;
    for (uint32_t i = 0u; i < len; i++)
        dst[i] = in[i];
}

static void model_clean(void *ctx, uint64_t va, uint32_t len)
{
    (void)ctx;
    ((fx_cache_fn_t)(uintptr_t)0x40d322dc)((void *)(uintptr_t)va, len);
}

static int model_trylock(void *ctx)
{
    (void)ctx;
    typedef int (*try_fn_t)(void *);
    uint32_t handle = *(const volatile uint32_t *)(uintptr_t)Z63_VA_IPU_MTX_SVC;
    if (handle == 0u)
        return 1;
    return ((try_fn_t)(uintptr_t)Z63_VA_OS_MTX_TRYLOCK)((void *)(uintptr_t)Z63_VA_IPU_MTX_SVC) != 0;
}

static void model_unlock(void *ctx)
{
    (void)ctx;
    typedef void (*unlock_fn_t)(void *);
    uint32_t handle = *(const volatile uint32_t *)(uintptr_t)Z63_VA_IPU_MTX_SVC;
    if (handle != 0u)
        ((unlock_fn_t)(uintptr_t)Z63_VA_OS_MTX_UNLOCK)((void *)(uintptr_t)Z63_VA_IPU_MTX_SVC);
}

static void model_sleep(void *ctx, uint32_t ms)
{
    (void)ctx;
    (void)fx_card_boot_wait_ms(0, ms);
}

static int selftest_present(void)
{
    int fd = fx_card_boot_open(0, Z63_ASSETS_SELFTEST_PATH, FX_TEXT_READ);
    if (fd < 0)
        return 0;
    (void)fx_card_boot_close(0, fd);
    return 1;
}

static int mtx_hold(void)
{
    typedef int (*try_fn_t)(void *);
    uint32_t handle = *(const volatile uint32_t *)(uintptr_t)Z63_VA_IPU_MTX_SVC;
    if (handle == 0u)
        return 0;
    return ((try_fn_t)(uintptr_t)Z63_VA_OS_MTX_TRYLOCK)(
        (void *)(uintptr_t)Z63_VA_IPU_MTX_SVC) != 0;
}

static void mtx_release(void)
{
    model_unlock(0);
}

void fx_z63_assets_backend_init(z63_assets_backend_t *backend)
{
    FxZ63PortState *port = fx_z63_port_state();
    memset(backend, 0, sizeof(*backend));
    backend->log.read32 = log_read32;
    backend->log.patch32 = log_patch32;
    backend->log.patch_block = log_patch_block;
    backend->log.writable = log_writable;
    backend->log.ctx = port;

    backend->font.ptrs_slot = (volatile uint64_t *)(uintptr_t)Z63_C201_FONT_PTRS_SLOT;
    backend->font.sizes_slot = (volatile uint64_t *)(uintptr_t)Z63_C201_FONT_SIZES_SLOT;
    backend->font.stock_ptrs_va = Z63_C201_STOCK_FONT_PTRS;
    backend->font.stock_sizes_va = Z63_C201_STOCK_FONT_SIZES;
    backend->font.cache = (volatile const struct z63_font_cache *)(uintptr_t)Z63_C201_FONT_CACHE_BASE;
    backend->font.fs_open = file_open;
    backend->font.fs_seek_end = font_seek_end;
    backend->font.fs_seek_set = file_seek_set;
    backend->font.fs_read = file_read;
    backend->font.fs_close = file_close;
    backend->font.alloc_persist = asset_alloc;
    backend->font.free_persist = asset_free;
    backend->font.alloc_dma_tmp = asset_alloc;
    backend->font.free_dma_tmp = asset_free;
    backend->font.dcache_inv_pre = font_inv;
    backend->font.dcache_inv_post = font_clean;
    backend->font.dcache_clean = font_clean;
    backend->font.mem_barrier = 0;
    backend->font.ctx = port;

    backend->model.pool_base_ptr_va = Z63_VA_IPU_POOL_BASE_PTR;
    backend->model.desc_ptr_va = Z63_VA_IPU_DESC_PTR;
    backend->model.load_cnt_va = Z63_VA_IPU_LOAD_COUNT;
    backend->model.pool_lo = Z63_IPU_POOL_LO;
    backend->model.pool_hi = Z63_IPU_POOL_HI;
    backend->model.pool_bytes = Z63_IPU_POOL_MAX_BYTES;
    backend->model.read_u64 = model_read_u64;
    backend->model.read_u32 = model_read_u32;
    backend->model.read_bytes = model_read_bytes;
    backend->model.write_bytes = model_write_bytes;
    backend->model.dcache_clean = model_clean;
    backend->model.mtx_trylock = model_trylock;
    backend->model.mtx_unlock = model_unlock;
    backend->model.sleep_ms = model_sleep;
    backend->model.fs_open = file_open;
    backend->model.fs_seek_set = file_seek_set;
    backend->model.fs_read = file_read;
    backend->model.fs_close = file_close;
    backend->model.alloc_tmp = asset_alloc;
    backend->model.free_tmp = asset_free;
    backend->model.ctx = port;

    backend->files.open = file_open;
    backend->files.size = file_size;
    backend->files.seek_set = file_seek_set;
    backend->files.read = file_read;
    backend->files.close = file_close;
    backend->files.ctx = port;
    backend->selftest = selftest_present;
    backend->mtx_hold = mtx_hold;
    backend->mtx_release = mtx_release;
    backend->ctx = port;
}

#else

/* Host fixture: the real probe/alias helpers only exist in the AArch64 Port. */
int fx_card_boot_code_writable(uintptr_t address, uint32_t bytes)
{
    (void)address;
    (void)bytes;
    return 1;
}

uint64_t fx_card_boot_translation(uintptr_t address, uint32_t write)
{
    (void)address;
    (void)write;
    return 0u;
}

void fx_z63_assets_backend_init(z63_assets_backend_t *backend)
{
    fx_test_z63_assets_backend(backend);
}

#endif

static z63_assets_backend_t *backend_of(FxZ63PortState *port)
{
    if (!port->assets_backend.init) {
        fx_z63_assets_backend_init(&port->assets_backend.backend);
        port->assets_backend.init = 1u;
    }
    return &port->assets_backend.backend;
}

z63_assets_backend_t *fx_z63_assets_backend(FxZ63PortState *port)
{
    return port ? backend_of(port) : 0;
}

int fx_z63_assets_log_rollback(FxZ63PortState *port)
{
    if (!port)
        return -1;
    z63_assets_backend_t *b = backend_of(port);
    int state = z63_log3g10_detect_io(&b->log);
    if (state == 0)
        return 0;
    int rc = z63_log3g10_apply_io(&b->log, 0);
    if (rc == 0 || rc == Z63_LOG3G10_ERR_MAPPING)
        return 0;
    return -1;
}

int fx_z63_assets_models_rollback(FxZ63PortState *port)
{
    if (!port)
        return -1;
    z63_assets_backend_t *b = backend_of(port);
    int rc = z63_ipu_restore_all_stock(&b->model);
    if (rc >= 0 || rc == Z63_IPU_ERR_NOT_READY || rc == Z63_IPU_ERR_BAD_POOL)
        return 0;
    return -1;
}

int fx_z63_assets_font_boot(FxZ63PortState *port)
{
    if (!port)
        return Z63_FONT_ERR_INVALID_ARG;
    if (atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire)) {
        if (!port->fenestra_allowed_fn ||
            !port->fenestra_allowed_fn(&port->fenestra_adapter, "zh_font"))
            return Z63_FONT_ERR_NOT_ACTIVE;
    }
    if (atomic_load_explicit(&port->font_active, memory_order_acquire))
        return Z63_FONT_OK_ALREADY_ACTIVE;
    z63_assets_backend_t *b = backend_of(port);
    int rc = z63_font_enable(&b->font, Z63_ASSETS_FONT_PATH);
    if (rc >= 0)
        atomic_store_explicit(&port->font_active, 1u, memory_order_release);
    return rc;
}

static FxResult log_state(FxZ63PortState *port, z63_assets_state_t *out)
{
    z63_assets_backend_t *b = backend_of(port);
    int state = z63_log_type_detect_io(&b->log);
    uint32_t nlog = crc32_range(&b->log, NLOG_TEMPLATE, LOG_TEMPLATE_BYTES);
    uint32_t hlg = crc32_range(&b->log, HLG_TEMPLATE, LOG_TEMPLATE_BYTES);
    uint32_t index = crc32_range(&b->log, CURVE_INDEX, LOG_CURVE_INDEX_BYTES);
    uint32_t cave = crc32_range(&b->log, LOG_CAVE, LOG_CAVE_BYTES);
    uint32_t tone = b->log.read32(b->log.ctx, LOG_TONE_SITE);
    uint32_t curve = b->log.read32(b->log.ctx, LOG_CURVE_ENTRY);
    uint32_t tag0 = b->log.read32(b->log.ctx, NLOG_TEMPLATE);
    uint32_t tag1 = b->log.read32(b->log.ctx, NLOG_TEMPLATE + 8ULL);
    int tag_ok = ((tag0 & 0xffffu) == 0x8001u) && ((tag1 & 0xffu) == (uint32_t)'N');
    int writable = fx_card_boot_code_writable((uintptr_t)LOG_CAVE, LOG_CAVE_BYTES);
    port->assets_log_cave_read = fx_card_boot_translation((uintptr_t)LOG_CAVE, 0u);
    port->assets_log_cave_write = fx_card_boot_translation((uintptr_t)LOG_CAVE, 1u);
    out->state = state > 0 ? 1u : 0u;
    out->detail = 0x8001u | (writable ? 0u : 0x10000u);
    out->a = cave;
    out->b = nlog;
    out->c = index;
    out->d = ((uint64_t)tone << 32) | curve;
    if (!tag_ok || state < 0)
        return FX_INTEGRITY;
    out->status = (uint32_t)(tag_ok ? 0u : 1u);
    out->reserved = hlg;
    return FX_OK;
}

static FxResult font_state(FxZ63PortState *port, z63_assets_state_t *out)
{
    z63_assets_backend_t *b = backend_of(port);
    struct z63_font_status_info info;
    int rc = z63_font_query(&b->font, &info);
    if (rc != Z63_FONT_OK)
        return FX_STATE;
    const uint64_t *stock = (const uint64_t *)(uintptr_t)b->font.stock_ptrs_va;
    out->state = (uint32_t)info.active;
    out->detail = info.cache_count;
    out->a = info.active_fid2_ptr;
    out->b = info.active_fid2_size;
    out->c = (uint64_t)info.has_cached_custom;
    out->d = stock ? stock[Z63_FONT_FID_ZH_CN] : 0u;
    return FX_OK;
}

static FxResult model_state(FxZ63PortState *port, uint32_t slot, z63_assets_state_t *out)
{
    z63_assets_backend_t *b = backend_of(port);
    uint32_t load = b->model.read_u32(b->model.ctx, b->model.load_cnt_va);
    uint64_t pool = b->model.read_u64(b->model.ctx, b->model.pool_base_ptr_va);
    uint64_t desc = b->model.read_u64(b->model.ctx, b->model.desc_ptr_va);
    out->detail = load;
    out->status = port->assets_last_detail;
    out->a = pool;
    out->b = desc;
    if (slot == Z63_ASSETS_SLOT_ANY) {
        out->state = load < Z63_IPU_MIN_LOAD_COUNT ? (uint32_t)Z63_ASSETS_STATE_ERR : 0u;
        return load < Z63_IPU_MIN_LOAD_COUNT ? FX_STATE : FX_OK;
    }
    if (slot >= Z63_IPU_SLOT_COUNT)
        return FX_ARGUMENT;
    uint32_t crc = 0u;
    int state = z63_ipu_detect_slot(&b->model, (z63_ipu_slot_t)slot, &crc);
    uint64_t slot_va = 0u;
    int resolved = z63_ipu_resolve_slot(&b->model, (z63_ipu_slot_t)slot, &slot_va);
    out->state = state < 0 ? (uint32_t)Z63_ASSETS_STATE_ERR : (uint32_t)state;
    out->c = resolved == Z63_IPU_OK ? slot_va : 0u;
    out->d = crc;
    return resolved == Z63_IPU_OK ? FX_OK : FX_CAPABILITY;
}

static FxResult read_state(FxZ63PortState *port, uint32_t group, uint32_t slot,
                           FxServiceReply *reply)
{
    z63_assets_state_t state;
    memset(&state, 0, sizeof(state));
    state.magic = Z63_ASSETS_MAGIC;
    state.group = group;
    FxResult result;
    if (group == Z63_ASSETS_LOG)
        result = log_state(port, &state);
    else if (group == Z63_ASSETS_FONT)
        result = font_state(port, &state);
    else if (group == Z63_ASSETS_MODEL)
        result = model_state(port, slot, &state);
    else
        return FX_ARGUMENT;
    memcpy(reply->data, &state, sizeof(state));
    reply->bytes = (uint32_t)sizeof(state);
    return result;
}

static void model_path(uint32_t model_id, z63_ipu_slot_t slot, uint32_t variant,
                       char path[64])
{
    const char *name = z63_ipu_variant_filename(slot,
                                                (z63_ipu_variant_t)variant);
    const char *prefix = Z63_ASSETS_MODEL_DIR;
    uint32_t n = 0u;
    while (prefix[n]) {
        path[n] = prefix[n];
        n++;
    }
    if (name) {
        while (*name)
            path[n++] = *name++;
        path[n] = '\0';
        return;
    }
    path[n++] = 'T';
    path[n++] = 'E';
    path[n++] = 'S';
    path[n++] = 'T';
    char digits[4];
    uint32_t count = 0u;
    uint32_t value = model_id;
    do {
        digits[count++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value && count < sizeof(digits));
    while (count) {
        path[n++] = digits[--count];
    }
    path[n++] = '.';
    path[n++] = 'B';
    path[n++] = 'I';
    path[n++] = 'N';
    path[n] = '\0';
}

static FxResult model_apply(FxZ63PortState *port, uint32_t slot, uint32_t mode)
{
    if (slot >= Z63_IPU_SLOT_COUNT)
        return FX_ARGUMENT;
    z63_assets_backend_t *b = backend_of(port);
    const z63_ipu_spec_t *spec = z63_ipu_get_spec((z63_ipu_slot_t)slot);
    if (!spec)
        return FX_ARGUMENT;
    uint32_t variant = mode;
    if (variant == 0u)
        variant = slot == Z63_IPU_SLOT_BIRD ? Z63_IPU_VARIANT_BIRD_V2
                                            : Z63_IPU_VARIANT_OPT;
    if (!z63_ipu_variant_valid((z63_ipu_slot_t)slot,
                               (z63_ipu_variant_t)variant))
        return FX_ARGUMENT;
    char path[64];
    model_path(spec->model_id, (z63_ipu_slot_t)slot, variant, path);
    int rc = z63_ipu_apply_variant_file(&b->model, (z63_ipu_slot_t)slot,
                                        (z63_ipu_variant_t)variant, path);
    if (rc == Z63_IPU_ERR_IO) {
        model_path(spec->model_id, (z63_ipu_slot_t)slot,
                   Z63_IPU_VARIANT_STOCK, path);
        rc = z63_ipu_apply_variant_file(&b->model, (z63_ipu_slot_t)slot,
                                        (z63_ipu_variant_t)variant, path);
    }
    switch (rc) {
    case Z63_IPU_OK:
        return FX_OK;
    case Z63_IPU_ERR_NOT_READY:
        port->assets_last_detail = Z63_ASSETS_DETAIL_MODEL_BASE + (uint32_t)(-rc);
        return FX_STATE;
    case Z63_IPU_ERR_BAD_POOL:
    case Z63_IPU_ERR_BAD_HDR:
    case Z63_IPU_ERR_BAD_CRC:
    case Z63_IPU_ERR_CMD_MISMATCH:
    case Z63_IPU_ERR_POOL_RANGE:
    case Z63_IPU_ERR_DESC_RANGE:
    case Z63_IPU_ERR_ENTRY_COUNT:
    case Z63_IPU_ERR_PCNNP_OFF:
    case Z63_IPU_ERR_ENTRY_TABLE:
    case Z63_IPU_ERR_ROM_HDR:
    case Z63_IPU_ERR_SLOT_RANGE:
    case Z63_IPU_ERR_SLOT_HDR:
    case Z63_IPU_ERR_ENTRY_MISS:
        port->assets_last_detail = Z63_ASSETS_DETAIL_MODEL_BASE + (uint32_t)(-rc);
        return FX_CAPABILITY;
    case Z63_IPU_ERR_BUSY:
        port->assets_last_detail = Z63_ASSETS_DETAIL_MODEL_BASE + (uint32_t)(-rc);
        return FX_BUSY;
    default:
        port->assets_last_detail = Z63_ASSETS_DETAIL_MODEL_BASE + (uint32_t)(-rc);
        return FX_IO;
    }
}

static FxResult apply_change(FxZ63PortState *port, uint32_t group,
                             const z63_assets_change_t *change)
{
    z63_assets_backend_t *b = backend_of(port);
    port->assets_last_detail = 0u;
    if (group == Z63_ASSETS_LOG) {
        if (change->action == Z63_ASSETS_REFRESH)
            return FX_OK;
        if (change->action != Z63_ASSETS_APPLY && change->action != Z63_ASSETS_RESTORE)
            return FX_ARGUMENT;
        port->assets_log_cave_read = fx_card_boot_translation((uintptr_t)LOG_CAVE, 0u);
        port->assets_log_cave_write = fx_card_boot_translation((uintptr_t)LOG_CAVE, 1u);
        uint32_t type = change->action == Z63_ASSETS_APPLY ?
            Z63_LOG_TYPE_LOG3G10 : Z63_LOG_TYPE_NLOG;
        int rc = z63_log_type_apply_io(&b->log, type);
        if (rc == 0) {
            port->assets_last_detail = 0u;
            return FX_OK;
        }
        if (rc == Z63_LOG3G10_ERR_MAPPING) {
            port->assets_last_detail = Z63_ASSETS_DETAIL_LOG_MAPPING;
            return FX_CAPABILITY;
        }
        if (rc == Z63_LOG3G10_ERR_PREIMAGE) {
            port->assets_last_detail = Z63_ASSETS_DETAIL_LOG_PREIMAGE;
            return FX_INTEGRITY;
        }
        port->assets_last_detail = Z63_ASSETS_DETAIL_LOG_IO;
        return FX_IO;
    }
    if (group == Z63_ASSETS_FONT) {
        if (change->action == Z63_ASSETS_REFRESH)
            return FX_OK;
        if (change->action == Z63_ASSETS_APPLY) {
            int rc = z63_font_enable(&b->font, Z63_ASSETS_FONT_PATH);
            if (rc >= 0 || rc == Z63_FONT_ERR_NOT_ACTIVE) {
                if (rc >= 0)
                    atomic_store_explicit(&port->font_active, 1u, memory_order_release);
                return FX_OK;
            }
            if (rc == Z63_FONT_ERR_CACHE_FULL)
                return FX_CAPABILITY;
            if (rc == Z63_FONT_ERR_FORMAT || rc == Z63_FONT_ERR_CORRUPT)
                return FX_INTEGRITY;
            return FX_IO;
        }
        if (change->action == Z63_ASSETS_RESTORE) {
            int rc = z63_font_restore_stock(&b->font);
            if (rc == Z63_FONT_OK || rc == Z63_FONT_ERR_NOT_ACTIVE)
                atomic_store_explicit(&port->font_active, 0u, memory_order_release);
            return rc == Z63_FONT_OK || rc == Z63_FONT_ERR_NOT_ACTIVE ? FX_OK : FX_STATE;
        }
        return FX_ARGUMENT;
    }
    if (group == Z63_ASSETS_MODEL) {
        switch (change->action) {
        case Z63_ASSETS_REFRESH:
            return FX_OK;
        case Z63_ASSETS_APPLY:
            return model_apply(port, change->slot, change->mode);
        case Z63_ASSETS_RESTORE: {
            if (change->slot >= Z63_IPU_SLOT_COUNT)
                return FX_ARGUMENT;
            int rc = z63_ipu_restore_stock(&b->model, (z63_ipu_slot_t)change->slot);
            if (rc != Z63_IPU_OK)
                port->assets_last_detail = Z63_ASSETS_DETAIL_MODEL_BASE + (uint32_t)(-rc);
            return rc == Z63_IPU_OK ? FX_OK : FX_IO;
        }
        case Z63_ASSETS_UNLOAD: {
            int rc = z63_ipu_restore_all_stock(&b->model);
            return rc >= 0 ? FX_OK : FX_IO;
        }
        case Z63_ASSETS_LOCK_HOLD:
            if (!b->mtx_hold || !b->mtx_hold())
                return FX_BUSY;
            port->assets_diag_mutex_held = 1u;
            return FX_OK;
        case Z63_ASSETS_LOCK_RELEASE:
            if (port->assets_diag_mutex_held && b->mtx_release) {
                b->mtx_release();
                port->assets_diag_mutex_held = 0u;
            }
            return FX_OK;
        default:
            return FX_ARGUMENT;
        }
    }
    return FX_ARGUMENT;
}

static void record(FxZ63PortState *port, uint32_t group, uint32_t action, uint32_t slot,
                   FxResult result, const z63_assets_state_t *state)
{
    if (port->assets_result.count >= Z63_ASSETS_STEPS)
        return;
    z63_assets_step_t *step = &port->assets_result.step[port->assets_result.count];
    step->group = group;
    step->action = action;
    step->slot = slot;
    step->result = (uint32_t)result;
    step->state = state ? state->state : (uint32_t)Z63_ASSETS_STATE_ERR;
    step->detail = state ? state->detail : 0u;
    port->assets_result.count++;
}

static void heartbeat(uint32_t group, uint32_t operation)
{
#if defined(__aarch64__)
    FxZ63PortState *port = fx_z63_port_state();
    if (port) {
        port->assets_heartbeat[0] = ASSETS_HEARTBEAT;
        port->assets_heartbeat[1] = group;
        port->assets_heartbeat[2] = operation;
        port->assets_heartbeat[3]++;
    }
#else
    (void)group;
    (void)operation;
#endif
}

static FxResult selftest_call(FxZ63PortState *port, uint32_t group, uint32_t action,
                              uint32_t slot, z63_assets_state_t *state)
{
    z63_assets_change_t change = {action, slot, 0u, 0u};
    FxResult result = apply_change(port, group, &change);
    FxServiceReply reply;
    memset(&reply, 0, sizeof(reply));
    (void)read_state(port, group, slot, &reply);
    memcpy(state, reply.data, sizeof(*state));
    record(port, group, action, slot, result, state);
    return result;
}

static void run_selftest(FxZ63PortState *port)
{
    z63_assets_state_t state;
    port->assets_result.magic = Z63_ASSETS_MAGIC;
    port->assets_result.sequence++;
    port->assets_result.count = 0u;
    port->assets_result.done = 1u;

    (void)selftest_call(port, Z63_ASSETS_LOG, Z63_ASSETS_REFRESH, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_LOG, Z63_ASSETS_APPLY, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_LOG, Z63_ASSETS_RESTORE, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_FONT, Z63_ASSETS_REFRESH, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_FONT, Z63_ASSETS_APPLY, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_FONT, Z63_ASSETS_RESTORE, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_REFRESH, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_APPLY, 2u, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_REFRESH, 2u, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_RESTORE, 2u, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_REFRESH, 2u, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_APPLY, 4u, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_LOCK_HOLD, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_APPLY, 2u, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_LOCK_RELEASE, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_UNLOAD, Z63_ASSETS_SLOT_ANY, &state);
    (void)selftest_call(port, Z63_ASSETS_MODEL, Z63_ASSETS_REFRESH, Z63_ASSETS_SLOT_ANY, &state);
    port->assets_result.done = 2u;
}

FxResult fx_z63_assets_resource(uint32_t operation, const FxServiceRequest *request,
                                FxServiceReply *reply)
{
    if (operation == FX_RESOURCE_ATTACH) {
        heartbeat(0xffffffffu, 0xffffffffu);
        return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
    }
    if (operation == FX_RESOURCE_DETACH || operation == FX_RESOURCE_PANIC)
        return FX_OK;
    if (operation != FX_RESOURCE_CALL)
        return FX_CAPABILITY;
    if (!request || !reply)
        return FX_ARGUMENT;
    if (request->arg[2] > Z63_ASSETS_SET || request->arg[3] >= Z63_ASSETS_GROUPS)
        return FX_ARGUMENT;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !fx_z63_port_admits_modules())
        return FX_INTERRUPTED;
    if (atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire)) {
        const char *feature_id =
            request->arg[3] == Z63_ASSETS_LOG ? "video_color_lut" :
            request->arg[3] == Z63_ASSETS_FONT ? "zh_font" :
            "ai_model_switch";
        if (!port->fenestra_allowed_fn ||
            !port->fenestra_allowed_fn(&port->fenestra_adapter, feature_id))
            return FX_CAPABILITY;
    }
    if (atomic_exchange_explicit(&port->assets_lock, 1u, memory_order_acquire))
        return FX_BUSY;
    reply->bytes = 0u;
    const uint32_t group = (uint32_t)request->arg[3];
    heartbeat(group, (uint32_t)request->arg[2]);
    const uint32_t slot = Z63_ASSETS_SLOT_ANY;
    FxResult result;
    if (request->arg[2] == Z63_ASSETS_GET) {
        if (request->bytes) {
            result = FX_ARGUMENT;
        } else {
            result = read_state(port, group, slot, reply);
            if (port->assets_selftest == 0u && backend_of(port)->selftest &&
                backend_of(port)->selftest()) {
                port->assets_selftest = 1u;
            }
            if (result == FX_OK && port->assets_selftest && port->assets_result.done == 0u)
                run_selftest(port);
        }
    } else {
        z63_assets_change_t change;
        if (request->bytes != sizeof(change)) {
            result = FX_ARGUMENT;
        } else {
            memcpy(&change, request->data, sizeof(change));
            if (change.reserved || change.action > Z63_ASSETS_UNLOAD) {
                result = FX_ARGUMENT;
            } else {
                result = apply_change(port, group, &change);
                if (result == FX_OK) {
                    FxServiceReply state_reply;
                    memset(&state_reply, 0, sizeof(state_reply));
                    FxResult state_result = read_state(port, group, change.slot, &state_reply);
                    reply->bytes = state_reply.bytes;
                    memcpy(reply->data, state_reply.data, state_reply.bytes);
                    if (state_result != FX_OK)
                        result = state_result;
                }
            }
        }
    }
    atomic_store_explicit(&port->assets_lock, 0u, memory_order_release);
    return result;
}
