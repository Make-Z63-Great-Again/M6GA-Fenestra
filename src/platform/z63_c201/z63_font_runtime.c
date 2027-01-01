/* Z6III C2.01 MiSans ZH_CN.HIF runtime loader and camera.assets.font v1 provider.
 * Zero .data/.bss: all mutable state lives in FxZ63FeatureState. */
#include "z63_features.h"
#include "../common/port_bootpkg.h"
#include "../common/port_card_dma.h"
#include "fenestra_memory.h"
#include "fenestra_resources.h"

static uint32_t u16_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void build_font_path(char out[40]) {
    static const char base[] = "A:\\FENESTRA\\" Z63_FONT_REL_PATH;
    memcpy(out, base, sizeof(base));
    out[0] = fx_port_active_drive();
}

static void dcache_clean_range(const void *addr, uint32_t bytes) {
#if defined(__aarch64__)
    uintptr_t p = (uintptr_t)addr & ~(uintptr_t)63u;
    uintptr_t end = (uintptr_t)addr + bytes;
    while (p < end) {
        __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
        p += 64u;
    }
    __asm__ volatile("dsb sy" ::: "memory");
#else
    (void)addr;
    (void)bytes;
#endif
}

static int hif_header_valid(const uint8_t *hif, uint32_t size) {
    if (!hif || size < Z63_FONT_HIF_MIN_BYTES || size > Z63_FONT_HIF_MAX_BYTES)
        return 0;
    if (hif[0] != 'h' || hif[1] != 'i' || hif[2] != 'f' || hif[3] != 1u)
        return 0;
    uint32_t cmap = u32_le(hif + 0x28u);
    uint32_t loca = u32_le(hif + 0x2cu);
    uint32_t glyf = u32_le(hif + 0x30u);
    if (cmap < 0x34u || cmap > size - 2u || loca <= cmap || glyf <= loca || glyf >= size)
        return 0;
    uint32_t count = u16_le(hif + cmap);
    return count >= 2u && cmap + 2u + count * 6u <= loca;
}

static uint32_t cache_count_hw(void) {
#if defined(__aarch64__)
    const volatile uint32_t *base = (const volatile uint32_t *)(uintptr_t)Z63_C201_FONT_CACHE_BASE;
    uint32_t c = base[0];
    return c > Z63_FONT_CACHE_MAX ? Z63_FONT_CACHE_MAX : c;
#else
    return 0u;
#endif
}

static int cache_holds_hw(uint64_t hif_ptr) {
#if defined(__aarch64__)
    const volatile uint8_t *base = (const volatile uint8_t *)(uintptr_t)Z63_C201_FONT_CACHE_BASE;
    const volatile struct z63_font_cache_entry *entries =
        (const volatile struct z63_font_cache_entry *)(const volatile void *)(base + 16u);
    uint32_t c = cache_count_hw();
    for (uint32_t i = 0u; i < c; ++i)
        if (entries[i].fid == Z63_FONT_FID_ZH_CN && entries[i].handle != 0u &&
            entries[i].font_ptr == hif_ptr)
            return 1;
#else
    (void)hif_ptr;
#endif
    return 0;
}

static uint32_t font_active_handle(const FxZ63FontState *f) {
#if defined(__aarch64__)
    uint64_t ptrs = *(const volatile uint64_t *)(uintptr_t)Z63_C201_FONT_PTRS_SLOT;
    uint64_t sizes = *(const volatile uint64_t *)(uintptr_t)Z63_C201_FONT_SIZES_SLOT;
    for (uint32_t i = 0u; i < Z63_FONT_BLOCKS; ++i) {
        const FxZ63FontBlock *b = &f->blocks[i];
        if (b->used && ptrs == (uint64_t)(uintptr_t)&b->blk->ram_ptrs[0] &&
            sizes == (uint64_t)(uintptr_t)&b->blk->ram_sizes[0] &&
            b->blk->magic == Z63_FONT_BLOCK_MAGIC && b->blk->hif_size == b->file_size)
            return i + 1u;
    }
    if (!ptrs || ptrs == Z63_C201_STOCK_FONT_PTRS) return 0u;
    return UINT32_MAX;
#else
    return atomic_load_explicit(&f->font_active, memory_order_acquire) ? 1u : 0u;
#endif
}

static FxZ63FontBlock *block_of(FxZ63FontState *f, uint32_t handle) {
    if (!handle || handle > Z63_FONT_BLOCKS || handle == f->pending_handle) return 0;
    FxZ63FontBlock *b = &f->blocks[handle - 1u];
    return b->used ? b : 0;
}

static int font_prepare_block(FxZ63FontBlock *b, uint32_t hif_size) {
    if (!b || hif_size > b->cap || !hif_header_valid(b->hif, hif_size)) return 0;
    b->blk->magic = Z63_FONT_BLOCK_MAGIC;
    b->blk->hif_size = hif_size;
    b->blk->stock_ptrs_va = Z63_C201_STOCK_FONT_PTRS;
    b->blk->stock_sizes_va = Z63_C201_STOCK_FONT_SIZES;
    b->blk->raw_alloc = b->raw;
    b->file_size = hif_size;
#if defined(__aarch64__)
    const volatile uint64_t *stock_ptrs = (const volatile uint64_t *)(uintptr_t)Z63_C201_STOCK_FONT_PTRS;
    const volatile uint32_t *stock_sizes = (const volatile uint32_t *)(uintptr_t)Z63_C201_STOCK_FONT_SIZES;
    for (uint32_t i = 0u; i < Z63_FONT_TABLE_ENTRIES; ++i) {
        b->blk->ram_ptrs[i] = stock_ptrs[i];
        b->blk->ram_sizes[i] = stock_sizes[i];
    }
#endif
    b->blk->ram_ptrs[Z63_FONT_FID_ZH_CN] = (uint64_t)(uintptr_t)b->hif;
    b->blk->ram_sizes[Z63_FONT_FID_ZH_CN] = hif_size;
    dcache_clean_range(b->blk, (uint32_t)sizeof(struct z63_font_block_hdr) + hif_size);
    return 1;
}

static void font_publish_block(FxPortState *s, FxZ63FeatureState *fs, FxZ63FontBlock *b) {
#if defined(__aarch64__)
    /* Update sizes before pointers so a larger HIF is never truncated mid-swap. */
    __asm__ volatile("dmb ish" ::: "memory");
    *(volatile uint64_t *)(uintptr_t)Z63_C201_FONT_SIZES_SLOT = (uint64_t)(uintptr_t)&b->blk->ram_sizes[0];
    __asm__ volatile("dsb sy" ::: "memory");
    *(volatile uint64_t *)(uintptr_t)Z63_C201_FONT_PTRS_SLOT = (uint64_t)(uintptr_t)&b->blk->ram_ptrs[0];
    __asm__ volatile("dsb sy; isb" ::: "memory");
#else
    (void)b;
#endif
    atomic_store_explicit(&fs->font.font_active, 1u, memory_order_release);
    fs->gate.armed_mask |= Z63_GATE_BIT_ZH_FONT;
    fx_z63_sync_text_styles(s);
}

/* Reclaim detached blocks once firmware stops caching them, so repeated font toggles never exhaust Z63_FONT_BLOCKS. */
static void font_reap_idle(FxZ63FontState *f, uint32_t active) {
    for (uint32_t i = 0u; i < Z63_FONT_BLOCKS; ++i) {
        FxZ63FontBlock *b = &f->blocks[i];
        if (!b->used || i + 1u == active || i + 1u == f->pending_handle) continue;
        if (cache_holds_hw((uint64_t)(uintptr_t)b->hif)) continue;
        fx_port_release(b->raw);
        memset(b, 0, sizeof(*b));
    }
}

static int font_alloc_slot(FxZ63FontState *f, uint32_t bytes, uint32_t *out_handle) {
    if (!bytes || bytes > Z63_FONT_HIF_MAX_BYTES) return 0;
    font_reap_idle(f, font_active_handle(f));
    for (uint32_t i = 0u; i < Z63_FONT_BLOCKS; ++i) {
        if (f->blocks[i].used) continue;
        uint32_t total = (uint32_t)sizeof(struct z63_font_block_hdr) + bytes + 511u + 64u;
        void *raw = fx_port_allocate(total);
        if (!raw) return 0;
        uintptr_t payload = ((uintptr_t)raw + sizeof(struct z63_font_block_hdr) + 511u) & ~(uintptr_t)511u;
        struct z63_font_block_hdr *blk = (struct z63_font_block_hdr *)(payload - sizeof(*blk));
        memset(blk, 0, sizeof(*blk));
        f->blocks[i] = (FxZ63FontBlock){
            .used = 1u, .file_size = 0u, .cap = bytes,
            .raw = raw, .blk = blk, .hif = (uint8_t *)(blk + 1)
        };
        *out_handle = i + 1u;
        return 1;
    }
    return 0;
}

void fx_z63_font_init(FxZ63FeatureState *fs) {
    if (!fs) return;
    memset(&fs->font, 0, sizeof(fs->font));
    fs->font.file_fd = -1;
}

void fx_z63_font_detach(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return;
#if defined(__aarch64__)
    volatile uint64_t *sizes_slot = (volatile uint64_t *)(uintptr_t)Z63_C201_FONT_SIZES_SLOT;
    volatile uint64_t *ptrs_slot = (volatile uint64_t *)(uintptr_t)Z63_C201_FONT_PTRS_SLOT;
    for (uint32_t i = 0u; i < Z63_FONT_BLOCKS; ++i) {
        const FxZ63FontBlock *b = &fs->font.blocks[i];
        if (!b->used) continue;
        if (*sizes_slot == (uint64_t)(uintptr_t)&b->blk->ram_sizes[0])
            *sizes_slot = Z63_C201_STOCK_FONT_SIZES;
        __asm__ volatile("dsb sy" ::: "memory");
        if (*ptrs_slot == (uint64_t)(uintptr_t)&b->blk->ram_ptrs[0])
            *ptrs_slot = Z63_C201_STOCK_FONT_PTRS;
        __asm__ volatile("dsb sy; isb" ::: "memory");
    }
#endif
    atomic_store_explicit(&fs->font.font_active, 0u, memory_order_release);
    fx_z63_sync_text_styles(s);
}

typedef uint32_t (*FxPortCardSeek64Fn)(int32_t, int64_t, uint32_t, uint64_t *);

static FxPortCardSeek64Fn find_card_seek64(const FxZ63FeatureState *fs) {
    if (!fs) return 0;
    const FxPlatform *p = &fs->platform;
    if (!p->bindings) return 0;
    static const char key[] = "camera.card.seek64";
    for (uint32_t i = 0u; i < p->count; ++i) {
        const FxNamedBinding *b = &p->bindings[i];
        if (!b->name || b->kind != FX_BIND_FUNCTION || b->abi != FX_CALL_U64_8 || !b->address)
            continue;
        uint32_t k = 0u;
        while (key[k] && b->name[k] == key[k]) ++k;
        if (!key[k] && !b->name[k])
            return (FxPortCardSeek64Fn)(uintptr_t)b->address;
    }
    return 0;
}

static int font_probe_size(const FxZ63FeatureState *fs, int32_t fd, uint32_t *out_size) {
    *out_size = 0u;
    FxPortCardSeek64Fn seek64 = find_card_seek64(fs);
    if (!seek64) return 1;
    uint64_t end_pos = 0u, start_pos = 0u;
    if (!seek64(fd, 0, FX_SEEK_END, &end_pos)) {
        return !fx_port_media_removed() && seek64(fd, 0, FX_SEEK_SET, &start_pos) && !start_pos;
    }
    if (end_pos < Z63_FONT_HIF_MIN_BYTES || end_pos > Z63_FONT_HIF_MAX_BYTES)
        return 0;
    if (fx_port_media_removed() || !seek64(fd, 0, FX_SEEK_SET, &start_pos) || start_pos != 0u)
        return 0;
    *out_size = (uint32_t)end_pos;
    return 1;
}

static int font_cancelled(FxPortState *s, FxZ63FeatureState *fs) {
    return fx_port_media_removed() || fx_startup_service_shutting_down(fx_port_core_startup(s)) ||
        !atomic_load(&fs->gate.master_on) || !fx_z63_gate_get_feature(fs, Z63_FEATURE_ZH_FONT) ||
        atomic_load(&fs->font.font_active);
}

static FxResult font_read(FxPortState *s, FxZ63FeatureState *fs, int32_t fd,
                          FxZ63FontBlock *b, uint32_t exact, uint32_t *total) {
    FxPortRawCardReadFn read = FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn);
    while (*total < b->cap) {
        if (font_cancelled(s, fs)) return FX_INTERRUPTED;
        uint32_t got = 0u, want = b->cap - *total;
        uint8_t *dst = b->hif + *total;
        /* Short reads can leave an unaligned tail. Resume direct reads at the next sector. */
        uint32_t tail = (512u - (*total & 511u)) & 511u;
        /* Match the package asset limit only for a measured, aligned file. */
        uint32_t cap = tail ? tail : (exact && exact <= 512u * 1024u ? exact : 32768u);
        if (want > cap) want = cap;
        ++fs->boot_log.font_reads;
        uint32_t rc = tail ? fx_port_card_read_bounced(read, fd, dst, want, &got) :
                             fx_port_card_read_aligned(read, fd, dst, want, &got);
        if (rc) return FX_IO;
        if (!got) break;
        *total += got;
        fs->boot_log.font_bytes += got;
        if (*total >= 4u && *total - got < 4u && memcmp(b->hif, "hif\001", 4u)) return FX_INTEGRITY;
    }
    return !*total || (exact && *total != exact) ? FX_IO : FX_OK;
}

/* Consume the open package here. Only the normal deferred tick publishes it. */
void fx_z63_font_stage_asset(FxPortState *s, FxBootPkg *pkg) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || font_cancelled(s, fs)) return;
    FxZ63FontState *f = &fs->font;
    if (f->pending_handle || block_of(f, f->autoload_handle)) return;
    FxZ63BootLog *log = &fs->boot_log;
    uint32_t handle = 0u;
    f->autoload_done = 1u; /* A damaged packaged font must not select a stale loose one. */
    f->last_error = FX_BUDGET;
    if (!font_alloc_slot(f, pkg->asset_bytes, &handle)) return;
    FxZ63FontBlock *b = block_of(f, handle);
    uint32_t reads = pkg->reads;
    uint64_t start = fx_load_ticks_now();
    f->last_error = fx_port_bootpkg_read_asset(pkg, b->hif, pkg->asset_bytes);
    uint64_t read_end = fx_load_ticks_now();
    log->font_reads += pkg->reads - reads;
    log->font_read += read_end - start;
    if (font_cancelled(s, fs)) f->last_error = FX_INTERRUPTED;
    log->font_ticks += fx_load_ticks_now() - start;
    if (f->last_error != FX_OK) {
        fx_port_release(b->raw);
        memset(b, 0, sizeof(*b));
        return;
    }
    log->font_bytes = pkg->asset_bytes;
    memcpy(f->pending_digest, pkg->directory + pkg->directory_bytes - 32u, 32u);
    f->pending_handle = (uint8_t)handle;
    f->autoload_done = 0u;
}

/* A pending slot stays private until both checks pass, even across a parked loader. */
static int prepare_staged(FxPortState *s, FxZ63FeatureState *fs) {
    FxZ63FontState *f = &fs->font;
    FxZ63FontBlock *b = &f->blocks[f->pending_handle - 1u];
    uint8_t digest[32];
    uint64_t start = fx_load_ticks_now();
    fx_sha256(b->hif, b->cap, digest);
    uint64_t checked = fx_load_ticks_now();
    fs->boot_log.font_verify += checked - start;
    if (font_cancelled(s, fs)) f->last_error = FX_INTERRUPTED;
    else if (memcmp(digest, f->pending_digest, 32u) || !font_prepare_block(b, b->cap))
        f->last_error = FX_INTEGRITY;
    fs->boot_log.font_prepare += fx_load_ticks_now() - checked;
    if (f->last_error == FX_OK) f->autoload_handle = f->pending_handle;
    else {
        fx_port_release(b->raw);
        memset(b, 0, sizeof(*b));
    }
    f->pending_handle = 0u;
    return f->last_error == FX_OK;
}

void fx_z63_font_autoload(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || fs->font.autoload_done || font_cancelled(s, fs)) return;
    FxZ63FontState *f = &fs->font;
    FxZ63BootLog *log = &fs->boot_log;
    f->autoload_done = 1u;
    f->last_error = FX_OK;
    if (f->pending_handle && !prepare_staged(s, fs)) return;
    FxZ63FontBlock *b = block_of(f, f->autoload_handle);
    uint64_t start = fx_load_ticks_now();
    if (b && b->file_size && b->blk->magic == Z63_FONT_BLOCK_MAGIC) {
        log->font_cached = !log->font_bytes;
    } else {
        char path[40];
        build_font_path(path);
        f->last_error = FX_IO;
        ++log->font_opens;
        int32_t fd = fx_port_card_open(path, 0u, 0u);
        log->font_open += fx_load_ticks_now() - start;
        if (fd < 0 || fx_port_media_removed()) return;
        uint32_t exact, handle = 0u, total = 0u;
        start = fx_load_ticks_now();
        int ok = font_probe_size(fs, fd, &exact);
        log->font_seek += fx_load_ticks_now() - start;
        if (ok && !font_cancelled(s, fs)) {
            f->last_error = FX_BUDGET;
            if (font_alloc_slot(f, exact ? exact : Z63_FONT_HIF_MAX_BYTES, &handle)) {
                b = block_of(f, handle);
                start = fx_load_ticks_now();
                f->last_error = font_read(s, fs, fd, b, exact, &total);
                log->font_read += fx_load_ticks_now() - start;
            }
        }
        start = fx_load_ticks_now();
        if (FX_PORT_CLOSE_FILE(fd)) f->last_error = FX_CLOSE;
        log->font_close += fx_load_ticks_now() - start;
        if (!handle) return;
        start = fx_load_ticks_now();
        if (font_cancelled(s, fs)) f->last_error = FX_INTERRUPTED;
        if (f->last_error == FX_OK && !font_prepare_block(b, total)) f->last_error = FX_INTEGRITY;
        log->font_prepare += fx_load_ticks_now() - start;
        if (f->last_error != FX_OK) {
            fx_port_release(b->raw);
            memset(b, 0, sizeof(*b));
            return;
        }
        f->autoload_handle = (uint8_t)handle;
        start = fx_load_ticks_now();
    }
    if (font_cancelled(s, fs)) return;
    font_publish_block(s, fs, b);
    uint64_t ready = fx_load_ticks_now();
    log->font_publish += ready - start;
    if (!log->font_ready && ready >= s->loader_start) log->font_ready = ready - s->loader_start;
}

static FxResult font_file_op(FxZ63FeatureState *fs, uint32_t cmd,
                             const FxServiceRequest *q, FxServiceReply *a) {
    if (cmd == FX_Z63_FONT_FILE_OPEN && q->bytes == 0u) {
        if (fs->font.file_fd >= 0) return FX_BUSY;
        char path[40];
        build_font_path(path);
        int32_t fd = fx_port_card_open(path, 0u, 0u);
        if (fd < 0) return FX_IO;
        fs->font.file_fd = fd;
        fs->font.file_size = 0u;
        return FX_OK;
    }
    if (cmd == FX_Z63_FONT_FILE_SIZE && q->bytes == sizeof(FxZ63FontHandle)) {
        if (fs->font.file_fd < 0) return FX_STALE;
        a->value[0] = fs->font.file_size;
        return FX_OK;
    }
    if (cmd == FX_Z63_FONT_FILE_READ && q->bytes == sizeof(FxZ63FontRead)) {
        FxZ63FontRead r;
        memcpy(&r, q->data, sizeof(r));
        if (fs->font.file_fd < 0 || !r.size || r.size > 512u) return FX_ARGUMENT;
        uint32_t done = 0u;
        uint32_t rc = fx_port_card_read_bounced(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
            fs->font.file_fd, a->data, r.size, &done);
        if (rc) return FX_IO;
        a->bytes = done;
        return FX_OK;
    }
    if (cmd == FX_Z63_FONT_FILE_CLOSE && q->bytes == sizeof(FxZ63FontHandle)) {
        if (fs->font.file_fd >= 0) {
            (void)FX_PORT_CLOSE_FILE(fs->font.file_fd);
            fs->font.file_fd = -1;
        }
        return FX_OK;
    }
    return FX_ARGUMENT;
}

static FxResult font_match(const FxZ63FontState *f, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63FontMatch req;
    if (q->bytes <= sizeof(req) || q->bytes > sizeof(req) + 512u) return FX_ARGUMENT;
    memcpy(&req, q->data, sizeof(req));
    uint32_t n = q->bytes - (uint32_t)sizeof(req);
    if (req.offset > req.file_size || n > req.file_size - req.offset) return FX_BOUNDS;
    a->value[0] = 0u;
    for (uint32_t i = 0u; i < Z63_FONT_BLOCKS; ++i) {
        const FxZ63FontBlock *b = &f->blocks[i];
        if (b->used && b->file_size == req.file_size && b->blk->magic == Z63_FONT_BLOCK_MAGIC &&
            !memcmp(b->hif + req.offset, q->data + sizeof(req), n))
            a->value[0] |= UINT64_C(1) << i;
    }
    return FX_OK;
}

static FxResult font_block_op(FxPortState *s, FxZ63FeatureState *fs, uint32_t cmd,
                              const FxServiceRequest *q, FxServiceReply *a) {
    if (cmd == FX_Z63_FONT_STATUS) {
        uint32_t h = font_active_handle(&fs->font);
        FxZ63FontStatus st = {h != 0u, cache_count_hw(), h, (h && h <= Z63_FONT_BLOCKS) ? fs->font.blocks[h - 1u].file_size : 0u};
        memcpy(a->data, &st, sizeof(st));
        a->bytes = (uint32_t)sizeof(st);
        return FX_OK;
    }
    if (cmd == FX_Z63_FONT_ALLOC && q->bytes == sizeof(FxZ63FontAlloc)) {
        FxZ63FontAlloc req;
        memcpy(&req, q->data, sizeof(req));
        uint32_t handle = 0u;
        if (!font_alloc_slot(&fs->font, req.bytes, &handle)) return FX_BUDGET;
        a->value[0] = handle;
        return FX_OK;
    }
    if (cmd == FX_Z63_FONT_WRITE && q->bytes > sizeof(FxZ63FontChunk)) {
        FxZ63FontChunk req;
        memcpy(&req, q->data, sizeof(req));
        FxZ63FontBlock *b = block_of(&fs->font, req.handle);
        if (!b || !req.size || req.size > 512u || req.offset > b->cap ||
            req.size > b->cap - req.offset || q->bytes != sizeof(req) + req.size)
            return FX_BOUNDS;
        if (b->file_size) return FX_STATE; /* Prepared blocks may still be pinned by the stock cache. */
        memcpy(b->hif + req.offset, q->data + sizeof(req), req.size);
        return FX_OK;
    }
    if (cmd == FX_Z63_FONT_PREPARE && q->bytes == sizeof(FxZ63FontPrepare)) {
        FxZ63FontPrepare req;
        memcpy(&req, q->data, sizeof(req));
        FxZ63FontBlock *b = block_of(&fs->font, req.handle);
        return (b && !b->file_size && font_prepare_block(b, req.hif_size)) ? FX_OK : FX_INTEGRITY;
    }
    if (cmd == FX_Z63_FONT_CLEAN && q->bytes == sizeof(FxZ63FontHandle)) {
        FxZ63FontHandle req;
        memcpy(&req, q->data, sizeof(req));
        FxZ63FontBlock *b = block_of(&fs->font, req.handle);
        if (!b) return FX_ARGUMENT;
        dcache_clean_range(b->blk, (uint32_t)sizeof(struct z63_font_block_hdr) + b->cap);
        return FX_OK;
    }
    if (cmd == FX_Z63_FONT_PUBLISH && q->bytes == sizeof(FxZ63FontHandle)) {
        FxZ63FontHandle req;
        memcpy(&req, q->data, sizeof(req));
        FxZ63FontBlock *b = block_of(&fs->font, req.handle);
        if (!b || !b->file_size) return FX_STATE;
        font_publish_block(s, fs, b);
        return FX_OK;
    }
    if (cmd == FX_Z63_FONT_RESTORE && q->bytes == sizeof(FxZ63FontHandle)) {
        fx_z63_font_detach(s);
        return FX_OK;
    }
    if (cmd == FX_Z63_FONT_FREE && q->bytes == sizeof(FxZ63FontHandle)) {
        FxZ63FontHandle req;
        memcpy(&req, q->data, sizeof(req));
        FxZ63FontBlock *b = block_of(&fs->font, req.handle);
        if (!b) return FX_ARGUMENT;
        if (font_active_handle(&fs->font) == req.handle || cache_holds_hw((uint64_t)(uintptr_t)b->hif)) return FX_BUSY;
        if (fs->font.autoload_handle == req.handle) fs->font.autoload_handle = 0u;
        fx_port_release(b->raw);
        memset(b, 0, sizeof(*b));
        return FX_OK;
    }
    return FX_ARGUMENT;
}

FxResult fx_z63_font_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                              FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx; (void)b; (void)owner; (void)token;
    if (op == FX_RESOURCE_ATTACH) { *cookie = 1u; return FX_OK; }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) { *cookie = 0u; return FX_OK; }
    if (op != FX_RESOURCE_CALL || !q || !a || !*cookie) return FX_STATE;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return FX_STATE;
    uint32_t cmd = (uint32_t)q->arg[2];
    if (cmd == FX_Z63_FONT_MATCH) return font_match(&fs->font, q, a);
    if (cmd >= FX_Z63_FONT_FILE_OPEN) return font_file_op(fs, cmd, q, a);
    return font_block_op(s, fs, cmd, q, a);
}
