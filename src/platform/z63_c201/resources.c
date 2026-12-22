#include "resources.h"
#include "z63_assets.h"
#include "h265_log3g10.h"
#include "sdk_services/z63_log_curve.h"
#include "sdk_services/z63_ai.h"
#include "sdk_services/z63_font.h"
#include "z63_fw_addrs.h"
#include "port.h"
#include "movie_trace_bridge.h"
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
#define ASSET_FILE_CHUNK 0x00010000u
#define ASSETS_HEARTBEAT 0x41535354u

enum { ASSETS_FILE_SLOTS = 4 };

static uint32_t crc32_update(uint32_t crc, const uint8_t *buf, uint32_t len)
{
    for (uint32_t i = 0u; i < len; ++i) {
        crc ^= buf[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return crc;
}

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
        crc = crc32_update(crc, buf, chunk);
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

static char s_asset_path[ASSETS_FILE_SLOTS][48];
static _Atomic uint32_t s_font_open_step;
static _Atomic int32_t s_font_open_rc;
static _Atomic uint32_t s_font_open_size;

void fx_z63_assets_font_open_diag(uint32_t out[3])
{
    if (!out) return;
    out[0] = atomic_load_explicit(&s_font_open_step, memory_order_acquire);
    out[1] = (uint32_t)atomic_load_explicit(&s_font_open_rc, memory_order_acquire);
    out[2] = atomic_load_explicit(&s_font_open_size, memory_order_acquire);
}

static void note_font_open(uint32_t step, int32_t rc, uint32_t size)
{
    atomic_store_explicit(&s_font_open_step, step, memory_order_release);
    atomic_store_explicit(&s_font_open_rc, rc, memory_order_release);
    atomic_store_explicit(&s_font_open_size, size, memory_order_release);
}

static void save_asset_path(int slot, const char *path)
{
    uint32_t i = 0u;
    while (path[i] && i + 1u < sizeof(s_asset_path[slot])) {
        s_asset_path[slot][i] = path[i];
        ++i;
    }
    s_asset_path[slot][i] = '\0';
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
    if (fd < 0) {
        note_font_open(1u, fd, 0u);
        return -1;
    }
    /* Keep the native descriptor and read on demand instead of buffering the
     * whole file: the late zh_font load runs after plugins claim heap, so a
     * 2 MiB buffer no longer fit. If seek64 fails (e.g. unmodeled on QEMU or
     * rejected by the card service), fall back to a 1 KiB stack scan so we
     * stay zero-heap and still get the exact file size. */
    uint64_t size = 0u;
    uint64_t pos = 0u;
    int seek_ok = fx_z63_card_seek64(fd, 0, 2u, &size) && size > 0u &&
                  size <= UINT32_MAX && fx_z63_card_seek64(fd, 0, 0u, &pos);
    if (!seek_ok) {
        note_font_open(2u, fd, (uint32_t)size);
        (void)fx_card_boot_close(0, fd);
        fd = fx_card_boot_open(0, path, FX_TEXT_READ);
        if (fd < 0) {
            note_font_open(4u, fd, (uint32_t)size);
            return -1;
        }
        uint8_t probe[1024];
        uint32_t total = 0u;
        int ok = 1;
        while (total <= 0x00400000u) {
            uint32_t actual = 0u;
            if (fx_card_boot_read_native(0, fd, probe, (uint32_t)sizeof(probe), &actual) != 0u ||
                actual > (uint32_t)sizeof(probe)) {
                ok = 0;
                break;
            }
            if (!actual)
                break;
            total += actual;
        }
        (void)fx_card_boot_close(0, fd);
        if (!ok || !total || total > 0x00400000u) {
            note_font_open(3u, ok ? 0 : -1, total);
            return -1;
        }
        fd = fx_card_boot_open(0, path, FX_TEXT_READ);
        if (fd < 0) {
            note_font_open(4u, fd, total);
            return -1;
        }
        size = total;
    }
    save_asset_path(slot, path);
    note_font_open(seek_ok ? 0u : 5u, fd, (uint32_t)size);
    port->assets_file[slot].data = (uint8_t *)(uintptr_t)(uint32_t)fd;
    port->assets_file[slot].size = (uint32_t)size;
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
    FxZ63AssetFile *f = &port->assets_file[fd];
    if (off > f->size)
        return -1;
    if (off == f->pos)
        return 0;
    uint64_t pos = 0u;
    if (fx_z63_card_seek64((int32_t)(uintptr_t)f->data, off, 0u, &pos)) {
        f->pos = off;
        return 0;
    }
    int32_t nat = (int32_t)(uintptr_t)f->data;
    uint32_t cur = f->pos;
    if (off < cur) {
        if (!s_asset_path[fd][0]) {
            note_font_open(6u, -1, off);
            return -1;
        }
        (void)fx_card_boot_close(0, nat);
        nat = fx_card_boot_open(0, s_asset_path[fd], FX_TEXT_READ);
        if (nat < 0) {
            f->data = (uint8_t *)(uintptr_t)(uint32_t)-1;
            f->pos = 0u;
            note_font_open(7u, nat, off);
            return -1;
        }
        f->data = (uint8_t *)(uintptr_t)(uint32_t)nat;
        cur = 0u;
    }
    uint8_t skip[1024];
    while (cur < off) {
        uint32_t want = off - cur;
        if (want > (uint32_t)sizeof(skip))
            want = (uint32_t)sizeof(skip);
        uint32_t actual = 0u;
        if (fx_card_boot_read_native(0, nat, skip, want, &actual) != 0u ||
            actual == 0u || actual > want) {
            f->pos = cur;
            note_font_open(8u, -1, cur);
            return -1;
        }
        cur += actual;
    }
    f->pos = off;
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
    uint32_t done = 0u;
    while (done < take) {
        uint32_t want = take - done;
        if (want > ASSET_FILE_CHUNK)
            want = ASSET_FILE_CHUNK;
        uint32_t actual = 0u;
        if (fx_card_boot_read_native(0, (int32_t)(uintptr_t)f->data,
                                     (uint8_t *)buf + done, want, &actual) != 0u ||
            actual > want)
            return -1;
        if (actual == 0u)
            break;
        done += actual;
    }
    if (done == 0u)
        return -1;
    f->pos += done;
    return (int)done;
}

static void file_close(void *ctx, int fd)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || fd < 0 || fd >= ASSETS_FILE_SLOTS || !port->assets_file[fd].used)
        return;
    int32_t nat = (int32_t)(uintptr_t)port->assets_file[fd].data;
    if (nat >= 0)
        (void)fx_card_boot_close(0, nat);
    s_asset_path[fd][0] = '\0';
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
    return port ? fx_z63_ai_rollback(port) : -1;
}

int fx_z63_assets_font_boot(FxZ63PortState *port)
{
    return fx_z63_font_boot(port);
}

int fx_z63_assets_font_restore(FxZ63PortState *port)
{
    return fx_z63_font_restore(port);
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
    int rc = fx_z63_font_query(port, &info);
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
    (void)slot;
    out->state = load < Z63_IPU_MIN_LOAD_COUNT ? (uint32_t)Z63_ASSETS_STATE_ERR : 0u;
    return load < Z63_IPU_MIN_LOAD_COUNT ? FX_STATE : FX_CAPABILITY;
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
        int rc = z63_svc_log_curve_apply(&b->log, type);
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
            int rc = fx_z63_font_boot(port);
            if (rc >= 0 || rc == Z63_FONT_ERR_NOT_ACTIVE) {
                return FX_OK;
            }
            if (rc == Z63_FONT_ERR_CACHE_FULL)
                return FX_CAPABILITY;
            if (rc == Z63_FONT_ERR_FORMAT || rc == Z63_FONT_ERR_CORRUPT)
                return FX_INTEGRITY;
            return FX_IO;
        }
        if (change->action == Z63_ASSETS_RESTORE) {
            int rc = fx_z63_font_restore(port);
            return rc == Z63_FONT_OK || rc == Z63_FONT_ERR_NOT_ACTIVE ? FX_OK : FX_STATE;
        }
        return FX_ARGUMENT;
    }
    if (group == Z63_ASSETS_MODEL) {
        switch (change->action) {
        case Z63_ASSETS_REFRESH:
            return FX_OK;
        case Z63_ASSETS_APPLY:
        case Z63_ASSETS_RESTORE:
        case Z63_ASSETS_UNLOAD:
            return FX_CAPABILITY;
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

/* The card-file triggered diagnostic self-test state machine and its config
 * path live in the assets_loader plugin (dev-assets-loader); the Port keeps
 * only the asset apply/restore and state-query primitives above. */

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
