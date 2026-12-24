#include "z63_font.h"
#include "fenestra_weak.h"

#include "../fenestra_gate.h"
#include "../port.h"
#include "../resources.h"
#include "z63_feature_catalog.h"
#include "fenestra_memory.h"
#include "zh_font_loader.h"
#include "z63_callbacks.h"
#ifdef FX_HOT_RESUME
#include "../hot_resume.h"
#endif

#define FONT_BLOCKS 2u
#define FONT_FILE_HANDLE 1u
#define FONT_CHUNK_MAX 512u

typedef struct {
    uint32_t used, file_size, cap;
    void *raw;
    struct z63_font_block_hdr *blk;
    uint8_t *hif;
} FontBlock;

static FontBlock blocks[FONT_BLOCKS];

#ifdef FX_HOT_RESUME
/* The stock font cache keeps pointing into a font it has opened, also after the
 * slots are stock again. So the block stays put across a resume, and the font
 * loaded the second time may only confirm bytes that are already there. */
typedef struct { void *raw; uint32_t payload, file_size, complete; } FontPin;
static FX_HOT_KEEP FontPin pins[FONT_BLOCKS];

static FontPin *pin_of(const void *raw)
{
    for (uint32_t i = 0u; raw && i < FONT_BLOCKS; ++i)
        if (pins[i].raw == raw) return &pins[i];
    return 0;
}

static int pin_idle(const FontPin *pin)
{
    for (uint32_t i = 0u; i < FONT_BLOCKS; ++i)
        if (blocks[i].used && blocks[i].raw == pin->raw) return 0;
    return 1;
}

static void pin_drop(const void *raw)
{
    FontPin *pin = pin_of(raw);
    if (pin) *pin = (FontPin){0};
}
#endif
static int file_fd = -1;
static uint32_t file_size;

static int font_allowed(const FxZ63PortState *port)
{
    if (!port) return 0;
    if (!atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    if (atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire))
        return 1;
    return fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_ZH_FONT);
}

static FontBlock *block_of(uint32_t handle)
{
    if (!handle || handle > FONT_BLOCKS) return 0;
    FontBlock *block = &blocks[handle - 1u];
    return block->used ? block : 0;
}

static uint32_t cache_count(const struct z63_font_ops *ops)
{
    if (!ops->cache) return 0u;
    uint32_t count = ops->cache->count;
    return count > Z63_FONT_CACHE_MAX ? Z63_FONT_CACHE_MAX : count;
}

static int cache_holds(const struct z63_font_ops *ops, uint64_t hif_ptr)
{
    uint32_t count = cache_count(ops);
    for (uint32_t i = 0u; i < count; ++i) {
        const volatile struct z63_font_cache_entry *entry = &ops->cache->entries[i];
        if (entry->fid == Z63_FONT_FID_ZH_CN && entry->handle != 0u &&
            entry->font_ptr == hif_ptr)
            return 1;
    }
    return 0;
}

static uint32_t active_handle(const z63_assets_backend_t *b)
{
    const struct z63_font_ops *ops = &b->font;
    uint64_t ptrs = *ops->ptrs_slot;
    uint64_t sizes = *ops->sizes_slot;
    for (uint32_t i = 0u; i < FONT_BLOCKS; ++i) {
        FontBlock *block = &blocks[i];
        if (block->used && ptrs == (uint64_t)(uintptr_t)&block->blk->ram_ptrs[0] &&
            sizes == (uint64_t)(uintptr_t)&block->blk->ram_sizes[0] &&
            block->blk->magic == Z63_FONT_BLOCK_MAGIC &&
            block->blk->hif_size == block->file_size)
            return i + 1u;
    }
    if (!ptrs || ptrs == ops->stock_ptrs_va)
        return 0u;
    return UINT32_MAX;
}

static FxResult font_status(FxZ63PortState *port, const FxServiceRequest *q,
                            FxServiceReply *a)
{
    if (q->bytes) return FX_ARGUMENT;
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b) return FX_STATE;
    uint32_t handle = active_handle(b);
    uint32_t active_size = 0u;
    if (handle > 0u && handle <= FONT_BLOCKS) {
        active_size = blocks[handle - 1u].file_size;
    } else if (handle == 0u && b->font.stock_sizes_va) {
        active_size =
            ((const uint32_t *)(uintptr_t)b->font.stock_sizes_va)[Z63_FONT_FID_ZH_CN];
    }
    FxZ63FontStatus status = {
        handle != 0u && handle != UINT32_MAX ? 1u : 0u,
        cache_count(&b->font),
        handle,
        active_size
    };
    memcpy(a->data, &status, sizeof(status));
    a->bytes = sizeof(status);
    return FX_OK;
}

static FxResult font_alloc(FxZ63PortState *port, const FxServiceRequest *q,
                           FxServiceReply *a)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63FontAlloc) || !font_allowed(port))
        return q->bytes != (uint32_t)sizeof(FxZ63FontAlloc) ? FX_ARGUMENT : FX_CAPABILITY;
    FxZ63FontAlloc request;
    memcpy(&request, q->data, sizeof(request));
    if (request.reserved || request.bytes < Z63_FONT_HIF_MIN_BYTES ||
        request.bytes > Z63_FONT_HIF_MAX_BYTES)
        return FX_ARGUMENT;
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b || !b->font.alloc_persist) return FX_CAPABILITY;
    uint32_t slot = FONT_BLOCKS;
    for (uint32_t i = 0u; i < FONT_BLOCKS; ++i)
        if (!blocks[i].used) { slot = i; break; }
    if (slot == FONT_BLOCKS) return FX_BUDGET;
    uint32_t cap = (request.bytes + 63u) & ~63u;
    uint32_t payload = (uint32_t)sizeof(struct z63_font_block_hdr) + cap;
#ifdef FX_HOT_RESUME
    FontPin *pin = 0;
    for (uint32_t i = 0u; i < FONT_BLOCKS && !pin; ++i)
        if (pins[i].raw && pin_idle(&pins[i]) && pins[i].payload == payload &&
            pins[i].file_size == request.bytes) pin = &pins[i];
    const int complete = pin && pin->complete;
    void *raw = pin ? pin->raw : 0;
    if (!pin) {
        for (uint32_t i = 0u; i < FONT_BLOCKS && !pin; ++i) {
            if (pins[i].raw && !pins[i].complete && pin_idle(&pins[i])) {
                if (b->font.free_persist) b->font.free_persist(b->font.ctx, pins[i].raw);
                pins[i] = (FontPin){0};
            }
            if (!pins[i].raw) pin = &pins[i];
        }
        if (!pin) return FX_BUDGET;
        raw = b->font.alloc_persist(b->font.ctx, payload + 64u);
        if (!raw) return FX_BUDGET;
        fx_hot_heap_forget(raw);
        *pin = (FontPin){raw, payload, request.bytes, 0u};
    }
#else
    const int complete = 0;
    void *raw = b->font.alloc_persist(b->font.ctx, payload + 64u);
    if (!raw) return FX_BUDGET;
#endif
    uintptr_t aligned = ((uintptr_t)raw + 63u) & ~(uintptr_t)63u;
    FontBlock *block = &blocks[slot];
    block->used = 1u;
    block->file_size = request.bytes;
    block->cap = cap;
    block->raw = raw;
    block->blk = (struct z63_font_block_hdr *)aligned;
    block->hif = (uint8_t *)(block->blk + 1);
    if (!complete) memset(block->blk, 0, payload);
    a->value[0] = slot + 1u;
    a->value[1] = cap;
    return FX_OK;
}

static FxResult font_write(FxZ63PortState *port, const FxServiceRequest *q)
{
    if (!font_allowed(port)) return FX_CAPABILITY;
    if (q->bytes < 16u || q->bytes > 16u + FONT_CHUNK_MAX) return FX_ARGUMENT;
    FxZ63FontChunk request;
    memcpy(&request, q->data, sizeof(request));
    FontBlock *block = block_of(request.handle);
    if (!block || request.reserved || !request.size || request.size > FONT_CHUNK_MAX ||
        q->bytes != 16u + request.size || request.offset > block->file_size ||
        request.size > block->file_size - request.offset)
        return FX_ARGUMENT;
#ifdef FX_HOT_RESUME
    const FontPin *pin = pin_of(block->raw);
    if (pin && pin->complete)
        return memcmp(block->hif + request.offset, q->data + 16u, request.size) ? FX_INTEGRITY : FX_OK;
#endif
    memcpy(block->hif + request.offset, q->data + 16u, request.size);
    return FX_OK;
}

static FxResult font_prepare(FxZ63PortState *port, const FxServiceRequest *q)
{
    if (!font_allowed(port)) return FX_CAPABILITY;
    if (q->bytes != (uint32_t)sizeof(FxZ63FontPrepare)) return FX_ARGUMENT;
    FxZ63FontPrepare request;
    memcpy(&request, q->data, sizeof(request));
    FontBlock *block = block_of(request.handle);
    z63_assets_backend_t *b = port ? fx_z63_assets_backend(port) : 0;
    if (!block || !b || request.reserved || request.reserved2 ||
        request.hif_size != block->file_size)
        return FX_ARGUMENT;
    const struct z63_font_ops *ops = &b->font;
    uint64_t cur_ptrs = *ops->ptrs_slot;
    uint64_t cur_sizes = *ops->sizes_slot;
    const uint64_t *ptrs = (const uint64_t *)(uintptr_t)(cur_ptrs ? cur_ptrs : ops->stock_ptrs_va);
    const uint32_t *sizes = (const uint32_t *)(uintptr_t)(cur_sizes ? cur_sizes : ops->stock_sizes_va);
    for (uint32_t i = 0u; i < Z63_FONT_TABLE_ENTRIES; ++i) {
        block->blk->ram_ptrs[i] = ptrs[i];
        block->blk->ram_sizes[i] = sizes[i];
    }
    block->blk->ram_ptrs[Z63_FONT_FID_ZH_CN] = (uint64_t)(uintptr_t)block->hif;
    block->blk->ram_sizes[Z63_FONT_FID_ZH_CN] = block->file_size;
    block->blk->magic = Z63_FONT_BLOCK_MAGIC;
    block->blk->hif_size = block->file_size;
    block->blk->stock_ptrs_va = ops->stock_ptrs_va;
    block->blk->stock_sizes_va = ops->stock_sizes_va;
    block->blk->raw_alloc = block->raw;
    return FX_OK;
}

static FxResult font_clean(FxZ63PortState *port, const FxServiceRequest *q)
{
    if (!font_allowed(port)) return FX_CAPABILITY;
    if (q->bytes != (uint32_t)sizeof(FxZ63FontHandle)) return FX_ARGUMENT;
    FxZ63FontHandle request;
    memcpy(&request, q->data, sizeof(request));
    FontBlock *block = block_of(request.handle);
    z63_assets_backend_t *b = port ? fx_z63_assets_backend(port) : 0;
    if (!block || request.reserved || !b) return FX_ARGUMENT;
    if (b->font.dcache_clean)
        b->font.dcache_clean(block->blk,
            (uint32_t)sizeof(struct z63_font_block_hdr) + block->cap);
    return FX_OK;
}

static FxResult font_publish(FxZ63PortState *port, const FxServiceRequest *q)
{
    if (!font_allowed(port)) return FX_CAPABILITY;
    if (q->bytes != (uint32_t)sizeof(FxZ63FontHandle)) return FX_ARGUMENT;
    FxZ63FontHandle request;
    memcpy(&request, q->data, sizeof(request));
    FontBlock *block = block_of(request.handle);
    z63_assets_backend_t *b = port ? fx_z63_assets_backend(port) : 0;
    if (!block || request.reserved || !b) return FX_ARGUMENT;
#ifdef FX_HOT_RESUME
    FontPin *pin = pin_of(block->raw);
    if (pin) pin->complete = 1u;
#endif
    if (b->font.mem_barrier) b->font.mem_barrier();
    *b->font.sizes_slot = (uint64_t)(uintptr_t)&block->blk->ram_sizes[0];
    if (b->font.mem_barrier) b->font.mem_barrier();
    *b->font.ptrs_slot = (uint64_t)(uintptr_t)&block->blk->ram_ptrs[0];
    if (b->font.mem_barrier) b->font.mem_barrier();
    atomic_store_explicit(&port->font_active, 1u, memory_order_release);
    return FX_OK;
}

static FxResult font_free(FxZ63PortState *port, const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63FontHandle)) return FX_ARGUMENT;
    FxZ63FontHandle request;
    memcpy(&request, q->data, sizeof(request));
    FontBlock *block = block_of(request.handle);
    z63_assets_backend_t *b = port ? fx_z63_assets_backend(port) : 0;
    if (!block || request.reserved || !b) return FX_ARGUMENT;
    if (*b->font.ptrs_slot == (uint64_t)(uintptr_t)&block->blk->ram_ptrs[0])
        return FX_BUSY;
#ifdef FX_HOT_RESUME
    const FontPin *pin = pin_of(block->raw);
    if (pin && pin->complete) { /* published before: the stock cache may hold it */
        memset(block, 0, sizeof(*block));
        return FX_OK;
    }
    pin_drop(block->raw);
#endif
    if (b->font.free_persist) b->font.free_persist(b->font.ctx, block->raw);
    memset(block, 0, sizeof(*block));
    return FX_OK;
}

static FxResult font_restore(FxZ63PortState *port, const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63FontHandle)) return FX_ARGUMENT;
    FxZ63FontHandle request;
    memcpy(&request, q->data, sizeof(request));
    FontBlock *block = block_of(request.handle);
    z63_assets_backend_t *b = port ? fx_z63_assets_backend(port) : 0;
    if (!block || request.reserved || !b) return FX_ARGUMENT;
    const struct z63_font_ops *ops = &b->font;
    if (*ops->ptrs_slot != (uint64_t)(uintptr_t)&block->blk->ram_ptrs[0] ||
        *ops->sizes_slot != (uint64_t)(uintptr_t)&block->blk->ram_sizes[0] ||
        block->blk->magic != Z63_FONT_BLOCK_MAGIC ||
        block->blk->hif_size != block->file_size)
        return FX_INTEGRITY;
    uint64_t hif_ptr = block->blk->ram_ptrs[Z63_FONT_FID_ZH_CN];
    void *raw = block->raw;
    if (ops->mem_barrier) ops->mem_barrier();
    *ops->sizes_slot = ops->stock_sizes_va;
    if (ops->mem_barrier) ops->mem_barrier();
    *ops->ptrs_slot = ops->stock_ptrs_va;
    if (ops->mem_barrier) ops->mem_barrier();
    atomic_store_explicit(&port->font_active, 0u, memory_order_release);
    if (raw && !cache_holds(ops, hif_ptr)) {
#ifdef FX_HOT_RESUME
        pin_drop(raw);
#endif
        if (ops->free_persist) ops->free_persist(ops->ctx, raw);
        memset(block, 0, sizeof(*block));
    }
    return FX_OK;
}

#ifdef FX_HOT_RESUME
/* Power-off: point both slots back at the stock tables without the plugin,
 * whose thread has already stopped. The block itself stays allocated. */
void fx_z63_font_detach(FxZ63PortState *port)
{
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b) return;
    const struct z63_font_ops *ops = &b->font;
    for (uint32_t i = 0u; i < FONT_BLOCKS; ++i) {
        const FontBlock *block = &blocks[i];
        if (!block->used) continue;
        if (*ops->sizes_slot == (uint64_t)(uintptr_t)&block->blk->ram_sizes[0])
            *ops->sizes_slot = ops->stock_sizes_va;
        atomic_thread_fence(memory_order_seq_cst);
        if (*ops->ptrs_slot == (uint64_t)(uintptr_t)&block->blk->ram_ptrs[0])
            *ops->ptrs_slot = ops->stock_ptrs_va;
        atomic_thread_fence(memory_order_seq_cst);
    }
    atomic_store_explicit(&port->font_active, 0u, memory_order_release);
}
#endif

static FxResult font_file_open(FxZ63PortState *port, const FxServiceRequest *q)
{
    if (q->bytes) return FX_ARGUMENT;
    if (!font_allowed(port)) return FX_CAPABILITY;
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b || !b->files.open) return FX_CAPABILITY;
    if (file_fd >= 0) return FX_BUSY;
    int fd = b->files.open(b->files.ctx, Z63_ASSETS_FONT_PATH);
    if (fd < 0) return FX_IO;
    uint32_t bytes = 0u;
    if (b->files.size(b->files.ctx, fd, &bytes) != 0 || !bytes) {
        b->files.close(b->files.ctx, fd);
        return FX_IO;
    }
    file_fd = fd;
    file_size = bytes;
    return FX_OK;
}

static FxResult font_file_size(FxZ63PortState *port, const FxServiceRequest *q,
                               FxServiceReply *a)
{
    if (!font_allowed(port)) return FX_CAPABILITY;
    if (q->bytes != (uint32_t)sizeof(FxZ63FontHandle)) return FX_ARGUMENT;
    FxZ63FontHandle request;
    memcpy(&request, q->data, sizeof(request));
    if (request.reserved || request.handle != FONT_FILE_HANDLE || file_fd < 0)
        return FX_STALE;
    a->value[0] = file_size;
    return FX_OK;
}

static FxResult font_file_read(FxZ63PortState *port, const FxServiceRequest *q,
                               FxServiceReply *a)
{
    if (!font_allowed(port)) return FX_CAPABILITY;
    if (q->bytes != (uint32_t)sizeof(FxZ63FontRead)) return FX_ARGUMENT;
    FxZ63FontRead request;
    memcpy(&request, q->data, sizeof(request));
    if (request.reserved || request.file != FONT_FILE_HANDLE || file_fd < 0)
        return FX_STALE;
    if (!request.size || request.size > FONT_CHUNK_MAX ||
        request.offset > file_size || request.size > file_size - request.offset)
        return FX_BOUNDS;
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b || b->files.seek_set(b->files.ctx, file_fd, request.offset) != 0)
        return FX_IO;
    int got = b->files.read(b->files.ctx, file_fd, a->data, request.size);
    if (got <= 0) return FX_IO;
    a->bytes = (uint32_t)got;
    return FX_OK;
}

static FxResult font_file_close(FxZ63PortState *port, const FxServiceRequest *q)
{
    if (q->bytes != (uint32_t)sizeof(FxZ63FontHandle)) return FX_ARGUMENT;
    FxZ63FontHandle request;
    memcpy(&request, q->data, sizeof(request));
    if (request.reserved || request.handle != FONT_FILE_HANDLE) return FX_STALE;
    if (file_fd >= 0) {
        z63_assets_backend_t *b = fx_z63_assets_backend(port);
        if (b && b->files.close) b->files.close(b->files.ctx, file_fd);
    }
    file_fd = -1;
    file_size = 0u;
    return FX_OK;
}

int fx_z63_font_boot(FxZ63PortState *port)
{
    if (!port) return Z63_FONT_ERR_INVALID_ARG;
    if (!font_allowed(port)) return Z63_FONT_ERR_NOT_ACTIVE;
    if (atomic_load_explicit(&port->font_active, memory_order_acquire))
        return Z63_FONT_OK_ALREADY_ACTIVE;
    FxResult result = fx_z63_callback_call(FX_Z63_CB_ZH_FONT,
                                           FX_Z63_CB_FONT_BOOT, 0u, 0u, 8000u);
    int rc = fx_z63_font_callback_result(result);
    if (rc >= 0)
        atomic_store_explicit(&port->font_active, 1u, memory_order_release);
    return rc;
}

int fx_z63_font_restore(FxZ63PortState *port)
{
    if (!port) return Z63_FONT_ERR_INVALID_ARG;
    /* Done here, not by the plugin: the plugin's own switch asks for this and
     * its thread would wait for itself. */
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b) return Z63_FONT_ERR_INVALID_ARG;
    const uint32_t handle = active_handle(b);
    if (handle == UINT32_MAX) return Z63_FONT_ERR_CORRUPT;
    if (handle) {
        const FxZ63FontHandle request = {.handle = handle};
        FxServiceRequest q = {.bytes = (uint32_t)sizeof(request)};
        memcpy(q.data, &request, sizeof(request));
        if (font_restore(port, &q) != FX_OK) return Z63_FONT_ERR_CORRUPT;
    }
    atomic_store_explicit(&port->font_active, 0u, memory_order_release);
    return Z63_FONT_OK;
}

int fx_z63_font_query(FxZ63PortState *port, struct z63_font_status_info *out)
{
    if (!port || !out) return Z63_FONT_ERR_INVALID_ARG;
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b) return Z63_FONT_ERR_INVALID_ARG;
    uint32_t handle = active_handle(b);
    out->active = handle != 0u && handle != UINT32_MAX ? 1 : 0;
    out->cache_count = cache_count(&b->font);
    out->has_cached_custom = 0;
    uint32_t count = cache_count(&b->font);
    for (uint32_t i = 0u; i < count; ++i) {
        const volatile struct z63_font_cache_entry *entry = &b->font.cache->entries[i];
        if (entry->fid == Z63_FONT_FID_ZH_CN && entry->handle &&
            entry->font_ptr != b->font.stock_ptrs_va) {
            out->has_cached_custom = 1;
            break;
        }
    }
    uint64_t ptrs = *b->font.ptrs_slot;
    uint64_t sizes = *b->font.sizes_slot;
    const uint64_t *p = (const uint64_t *)(uintptr_t)(ptrs ? ptrs : b->font.stock_ptrs_va);
    const uint32_t *s = (const uint32_t *)(uintptr_t)(sizes ? sizes : b->font.stock_sizes_va);
    out->active_fid2_ptr = p ? p[Z63_FONT_FID_ZH_CN] : 0u;
    out->active_fid2_size = s ? s[Z63_FONT_FID_ZH_CN] : 0u;
    return Z63_FONT_OK;
}

static uint16_t rd_le16_font(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_le32_font(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int z63_font_glyph_present(const struct z63_font_ops *ops, uint32_t cp)
{
    if (!ops || !ops->ptrs_slot || !ops->stock_ptrs_va)
        return 1;
    uint64_t ptrs = *ops->ptrs_slot;
    if (!ptrs || ptrs == ops->stock_ptrs_va)
        return 1;
    const struct z63_font_block_hdr *hdr =
        (const struct z63_font_block_hdr *)(uintptr_t)(
            ptrs - offsetof(struct z63_font_block_hdr, ram_ptrs));
    if (hdr->magic != Z63_FONT_BLOCK_MAGIC || hdr->stock_ptrs_va != ops->stock_ptrs_va)
        return 1;
    const uint8_t *buf = (const uint8_t *)(hdr + 1);
    uint32_t size = hdr->hif_size;
    /* The files and the camera's own fonts start with "hif" and 1; an all-capitals mark is not a font. */
    if (size < 0x40u || buf[0] != 'h' || buf[1] != 'i' || buf[2] != 'f' || buf[3] != 1u)
        return 1;
    uint16_t flags = rd_le16_font(buf + 6);
    uint32_t cmap = rd_le32_font(buf + 0x28u) + ((flags & 4u) ? 0x10u : 0u); /* flag 4: 16 bytes of its own first */
    uint32_t loca = rd_le32_font(buf + 0x2Cu);
    if (loca > size || cmap >= loca || cmap + 2u > loca)
        return 1;
    uint16_t ranges = rd_le16_font(buf + cmap);
    if ((uint64_t)2u + (uint64_t)ranges * 6u > (uint64_t)(loca - cmap))
        return 1;
    for (uint16_t i = 0; i < ranges; ++i) {
        const uint8_t *at = buf + cmap + 2u + (uint32_t)i * 6u;
        uint32_t first = rd_le16_font(at);
        uint32_t span = rd_le16_font(at + 4u);
        if (cp >= first && cp < first + span)
            return 1;
    }
    return 0;
}

FxResult z63_svc_font_call(FxZ63PortState *port,
                           const FxServiceRequest *q, FxServiceReply *a)
{
    if (!port || !q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    a->bytes = 0u;
    switch ((uint32_t)q->arg[2]) {
    case FX_Z63_FONT_STATUS: return font_status(port, q, a);
    case FX_Z63_FONT_ALLOC: return font_alloc(port, q, a);
    case FX_Z63_FONT_WRITE: return font_write(port, q);
    case FX_Z63_FONT_PREPARE: return font_prepare(port, q);
    case FX_Z63_FONT_CLEAN: return font_clean(port, q);
    case FX_Z63_FONT_PUBLISH: return font_publish(port, q);
    case FX_Z63_FONT_FREE: return font_free(port, q);
    case FX_Z63_FONT_RESTORE: return font_restore(port, q);
    case FX_Z63_FONT_FILE_OPEN: return font_file_open(port, q);
    case FX_Z63_FONT_FILE_SIZE: return font_file_size(port, q, a);
    case FX_Z63_FONT_FILE_READ: return font_file_read(port, q, a);
    case FX_Z63_FONT_FILE_CLOSE: return font_file_close(port, q);
    default: return FX_ARGUMENT;
    }
}

#include "z63_gate_ops.h"

FX_WEAK_DECL(int, fx_z63_assets_font_boot, (FxZ63PortState *));
FX_WEAK_DECL(int, fx_z63_assets_font_restore, (FxZ63PortState *));

static int font_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ARM) {
        if (!FX_WEAK_HOOK_PRESENT(fx_z63_assets_font_boot))
            return -1;
        int rc = fx_z63_assets_font_boot(port);
        port->fenestra_adapter.font_last_result = rc;
        if (rc < 0)
            return -1;
        port->fenestra_adapter.font_armed = 1u;
        return 0;
    }
    if (op == Z63_GATE_OP_ROLLBACK) {
        if (!FX_WEAK_HOOK_PRESENT(fx_z63_assets_font_restore))
            return 0;
        int rc = fx_z63_assets_font_restore(port);
        port->fenestra_adapter.font_last_result = rc;
        if (rc != Z63_FONT_OK && rc != Z63_FONT_ERR_NOT_ACTIVE)
            return -1;
        port->fenestra_adapter.font_armed = 0u;
        return 0;
    }
    if (op == Z63_GATE_OP_IS_ENABLED)
        return port && port->fenestra_adapter.font_armed != 0;
    return 0;
}

Z63_GATE_REGISTER_FEATURE(zh_font, {
    .id_code = Z63_FEATURE_ZH_FONT,
    .flags = Z63_GATE_FF_DEFER_FONT | Z63_GATE_FF_USER_OFF_STICKY,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_IS_ENABLED,
    .control = font_gate_ctrl,
});
