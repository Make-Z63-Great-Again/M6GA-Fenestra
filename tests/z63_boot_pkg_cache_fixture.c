#include "catalog.h"
#include "boot_package_cache.h"
#include "fenestra_boot_package.h"
#include "fenestra_memory.h"
#include "port.h"
#include "sdk.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char name[32];
    const uint8_t *data;
    uint32_t bytes;
    uint64_t mtime;
    uint8_t attr;
} FakeFile;

static FakeFile g_files[8];
static uint32_t g_file_count;
static uint32_t g_dir_idx;
static int g_open_fd;
static uint32_t g_open_pos;
static uint32_t g_file_opens;
static uint32_t g_file_reads;
static uint32_t g_file_closes;
static uint32_t g_dir_opens;
static uint32_t g_allocs;
static uint32_t g_frees;
static uint8_t g_identity[32];
static FxPlatform g_platform;

const FxPlatform *fx_z63_sdk_platform(void) { return &g_platform; }
/* Unused stubs required when linking src/module_manager.c for fx_module_index_*. */
FxResult fx_platform_init(FxPlatformOwner *o, const FxPlatform *p, uint32_t owner, uint32_t gen, uint32_t caps) {
    (void)o; (void)p; (void)owner; (void)gen; (void)caps; return FX_CAPABILITY;
}
FxResult fx_platform_dispatch(FxPlatformOwner *o, const FxServiceRequest *q, FxServiceReply *a) {
    (void)o; (void)q; (void)a; return FX_CAPABILITY;
}
FxResult fx_ui_poll_message(FxPlatformOwner *o, void *m, uint32_t cap, uint32_t *bytes) {
    (void)o; (void)m; (void)cap; if (bytes) *bytes = 0u; return FX_EMPTY;
}
int fx_card_port_boot_aborted(void) { return 0; }
int fx_card_port_card_mounted(void) { return 1; }
FxZ63PortState *fx_z63_port_state(void) { return 0; }
static uint32_t g_refuse_bytes; /* blocks this large are refused, 0 = none */
static uint32_t g_refuse_exact;
void *fx_card_boot_allocate(void *ctx, uint32_t bytes) {
    (void)ctx;
    if ((g_refuse_bytes && bytes >= g_refuse_bytes) || (g_refuse_exact && bytes == g_refuse_exact)) return 0;
    ++g_allocs;
    return calloc(1u, bytes);
}
void fx_card_boot_release(void *ctx, void *p) { (void)ctx; if (p) { ++g_frees; free(p); } }
uint64_t fx_card_boot_clock_ms(void *ctx) { (void)ctx; return 100u; }

uint32_t fx_z63_directory_open(const char *path, int32_t *dir) {
    (void)path;
    ++g_dir_opens;
    if (strstr(path, "PLUGINS")) { *dir = -1; return UINT32_C(0x80000010); }
    g_dir_idx = 0u;
    *dir = 7;
    return 0u;
}
uint32_t fx_z63_directory_next(int32_t dir, void *raw_out) {
    (void)dir;
    if (g_dir_idx >= g_file_count) return UINT32_C(0x80000030);
    FakeFile *f = &g_files[g_dir_idx++];
    uint8_t *raw = (uint8_t *)raw_out;
    memset(raw, 0, 0x220u);
    size_t n = strlen(f->name);
    for (size_t i = 0; i < n && i < 31u; ++i) {
        raw[14u + 2u * i] = (uint8_t)f->name[i];
    }
    raw[0x20eu] = f->attr;
    for (uint32_t i = 0u; i < 8u; ++i) raw[0x210u + i] = (uint8_t)(f->mtime >> (i * 8u));
    for (uint32_t i = 0u; i < 4u; ++i) raw[0x218u + i] = (uint8_t)(f->bytes >> (i * 8u));
    return 0u;
}
uint32_t fx_z63_directory_close(int32_t dir) { (void)dir; return 0u; }

static int find_by_path(const char *path) {
    const char *base = strrchr(path, '\\');
    base = base ? base + 1 : path;
    for (uint32_t i = 0u; i < g_file_count; ++i) {
        if (!strcmp(g_files[i].name, base)) return (int)i;
    }
    return -1;
}

int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode) {
    (void)ctx; (void)mode;
    ++g_file_opens;
    int idx = find_by_path(path);
    if (idx < 0) return -1;
    g_open_fd = idx + 1;
    g_open_pos = 0u;
    return g_open_fd;
}
uint32_t fx_card_boot_read_native(void *ctx, int32_t fd, void *buf, uint32_t len, uint32_t *actual) {
    (void)ctx;
    ++g_file_reads;
    if (fd <= 0 || fd > (int32_t)g_file_count) return UINT32_C(0x80000001);
    FakeFile *f = &g_files[fd - 1];
    uint32_t rem = g_open_pos < f->bytes ? f->bytes - g_open_pos : 0u;
    if (rem > len) rem = len;
    if (rem) memcpy(buf, f->data + g_open_pos, rem);
    g_open_pos += rem;
    *actual = rem;
    return 0u;
}
uint32_t fx_card_boot_close(void *ctx, int32_t fd) { (void)ctx; (void)fd; ++g_file_closes; g_open_fd = 0; return 0u; }

static void reset_counters(void) {
    g_file_opens = g_file_reads = g_file_closes = g_dir_opens = 0u;
    g_allocs = g_frees = 0u;
}

static uint8_t *slurp(const char *path, uint32_t *out_bytes) {
    FILE *f = fopen(path, "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    assert(n > 0);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n);
    assert(b && fread(b, 1u, (size_t)n, f) == (size_t)n);
    fclose(f);
    *out_bytes = (uint32_t)n;
    return b;
}

int main(int argc, char **argv) {
    assert(argc == 5);
    /* argv: mode wlm_a wlm_b bootpkg */
    const char *mode = argv[1];
    uint32_t na = 0u, nb = 0u, np = 0u;
    uint8_t *wa = slurp(argv[2], &na);
    uint8_t *wb = slurp(argv[3], &nb);
    uint8_t *pkg = slurp(argv[4], &np);
    memcpy(g_identity, wa + 24u, 32u);
    memcpy(g_platform.module_identity, g_identity, 32u);

    g_files[0] = (FakeFile){"rawprec.wlm", wa, na, 0u, 0x20u};
    g_files[1] = (FakeFile){"other.wlm", wb, nb, 0u, 0x20u};
    g_files[2] = (FakeFile){"BOOTPKG.BIN", pkg, np, 0u, 0x20u};
    g_file_count = 3u;

    FxModuleInventory inv = {0};
    FxZ63BootPkgHolder *holder = 0;
    reset_counters();

    if (!strcmp(mode, "ok")) {
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder != 0 && inv.count == 2u);
        assert(fx_z63_boot_pkg_status() == FX_Z63_BPKG_OK);
        assert(g_file_opens == 1u && g_file_closes == 1u && g_file_reads == 1u);
        assert(!strcmp(inv.entries[0].id, "rawprec"));
        fx_z63_boot_pkg_retain(holder);
        fx_z63_boot_pkg_release(holder);
        fx_z63_boot_pkg_release(holder);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "low_memory") || !strcmp(mode, "low_memory_one") ||
               !strcmp(mode, "low_memory_corrupt")) {
        /* The stock heap refuses the whole-package buffer: still one more open,
         * no directory call, and the same bytes for every plugin. */
        const int one = !strcmp(mode, "low_memory_one"), bad = !strcmp(mode, "low_memory_corrupt");
        g_refuse_bytes = 100000u;
        if (one) g_refuse_exact = nb;
        if (bad) pkg[np - 1u] ^= 1u;
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(inv.count == 2u);
        if (bad) {
            assert(holder == 0 && fx_z63_boot_pkg_status() == FX_Z63_BPKG_CORRUPT);
        } else {
            assert(holder != 0 && fx_z63_boot_pkg_status() == FX_Z63_BPKG_OK);
            assert(g_file_opens == 2u && g_file_closes == 2u && g_dir_opens == 0u);
            assert(fx_z63_catalog_needs_dir_verify());
            uint32_t bytes = 0u;
            const FxBootPackageEntry *e = fx_boot_package_find(&holder->pkg, "rawprec");
            const uint8_t *data = fx_z63_boot_pkg_slice(holder, e, &bytes);
            assert(bytes == na && !memcmp(data, wa, na));
            assert(inv.entries[0].bytes == na && !strcmp(inv.entries[0].id, "rawprec"));
            e = fx_boot_package_find(&holder->pkg, "other");
            data = fx_z63_boot_pkg_slice(holder, e, &bytes);
            assert(one ? !data && !bytes : bytes == nb && !memcmp(data, wb, nb));
            assert(inv.entries[1].bytes == nb && inv.entries[1].image_bytes);
            fx_z63_boot_pkg_release(holder);
        }
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "missing")) {
        g_file_count = 2u;
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder == 0 && inv.count == 2u);
        assert(fx_z63_boot_pkg_status() == FX_Z63_BPKG_MISSING);
        /* Fast path probes PLUGINS\BOOTPKG.BIN and FENESTRA\BOOTPKG.BIN before
         * falling back to directory scan + opening the 2 .wlm files. */
        assert(g_file_opens == 4u && g_file_closes == 2u);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "corrupt")) {
        pkg[np - 1u] ^= 1u;
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder == 0 && inv.count == 2u);
        assert(fx_z63_boot_pkg_status() == FX_Z63_BPKG_CORRUPT);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "stale")) {
        pkg[40u] ^= 1u;
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder == 0 && inv.count == 2u);
        assert(fx_z63_boot_pkg_status() == FX_Z63_BPKG_STALE);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "size_mismatch")) {
        g_files[1].bytes = nb + 4u;
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder != 0 && fx_z63_catalog_needs_dir_verify());
        FxModuleInventory fallback = {0};
        int matched = -1;
        assert(fx_z63_catalog_verify_deferred(holder, &fallback, &matched) == FX_OK);
        assert(matched == 0 && fx_z63_boot_pkg_status() == FX_Z63_BPKG_MISMATCH);
        fx_modules_destroy(&fallback);
        fx_z63_boot_pkg_release(holder);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "same_size")) {
        /* Another build of the same length: only the digest in its header differs. */
        wb[0x38] ^= 1u;
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder != 0 && fx_z63_catalog_needs_dir_verify());
        int matched = -1;
        assert(fx_z63_catalog_verify_deferred(holder, 0, &matched) == FX_OK);
        FxZ63BootPkgMeta meta;
        fx_z63_boot_pkg_get_meta(&meta);
        assert(matched == 0 && !meta.valid && fx_z63_boot_pkg_status() == FX_Z63_BPKG_MISMATCH);
        fx_z63_boot_pkg_release(holder);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "extra_wlm")) {
        g_files[3] = (FakeFile){"extra.wlm", wb, nb, 0u, 0x20u};
        g_file_count = 4u;
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder != 0 && fx_z63_catalog_needs_dir_verify());
        FxModuleInventory fallback = {0};
        int matched = -1;
        assert(fx_z63_catalog_verify_deferred(holder, &fallback, &matched) == FX_OK);
        assert(matched == 0 && fx_z63_boot_pkg_status() == FX_Z63_BPKG_MISMATCH);
        fx_modules_destroy(&fallback);
        fx_z63_boot_pkg_release(holder);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "disabled_conflict")) {
        g_files[3] = (FakeFile){"other.wlm.disabled", wb, nb, 0u, 0x20u};
        g_file_count = 4u;
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder != 0 && fx_z63_catalog_needs_dir_verify());
        FxModuleInventory fallback = {0};
        int matched = -1;
        assert(fx_z63_catalog_verify_deferred(holder, &fallback, &matched) == FX_OK);
        assert(matched == 0 && fallback.count == 1u);
        assert(fx_z63_boot_pkg_status() == FX_Z63_BPKG_MISMATCH);
        fx_modules_destroy(&fallback);
        fx_z63_boot_pkg_release(holder);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "mtime_mismatch")) {
        g_files[0].mtime = UINT64_C(1700000999);
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder != 0 && fx_z63_catalog_needs_dir_verify());
        FxModuleInventory fallback = {0};
        int matched = -1;
        assert(fx_z63_catalog_verify_deferred(holder, &fallback, &matched) == FX_OK);
        assert(matched == 0 && fallback.count == 2u);
        assert(fx_z63_boot_pkg_status() == FX_Z63_BPKG_MISMATCH);
        fx_modules_destroy(&fallback);
        fx_z63_boot_pkg_release(holder);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else if (!strcmp(mode, "mtime_zero_ok")) {
        g_files[0].mtime = 0u;
        assert(fx_z63_catalog_collect_pkg(&inv, &holder) == FX_OK);
        assert(holder != 0 && inv.count == 2u && fx_z63_catalog_needs_dir_verify());
        int matched = -1;
        assert(fx_z63_catalog_verify_deferred(holder, 0, &matched) == FX_OK);
        assert(matched == 1 && fx_z63_boot_pkg_status() == FX_Z63_BPKG_OK);
        fx_z63_boot_pkg_release(holder);
        fx_modules_destroy(&inv);
        assert(g_allocs == g_frees);
    } else {
        return 2;
    }

    free(wa); free(wb); free(pkg);
    return 0;
}
