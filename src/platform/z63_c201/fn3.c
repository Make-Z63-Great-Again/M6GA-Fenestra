/* Fn3 on the C2.01 Port: the f2/g2/f3 assignment rows and tables generated
 * from the stock image (host/z63_fn3_layout.py), plus the MCU switch-report
 * filter that turns a simultaneous Fn1 + Fn2 into Fn3. Every firmware word is
 * gated on its exact stock preimage first; nothing is written when any gate
 * fails, and the entry hooks go in last. */
#include "fn3.h"
#include "storage_paths.h"
#include "../../card_boot_native.h"

#define FN3_CFG_PATH FX_Z63_CONFIG_DIR "\\FN3.CFG"

#define FN3_HOOK UINT64_C(0x40D2BD94)
#define FN3_HOOK_STOCK 0x17FFFE31u
#define FN3_CAVE UINT64_C(0x416F6000)

struct fn3_native_blob { uint64_t address; const uint8_t *bytes; uint32_t size; };
struct fn3_native_page { uint64_t address, stock_rows, stock_events; uint32_t stock_count,
                                fn3_rows, fn3_events; uint32_t fn3_count; };
struct fn3_native_window { uint64_t address, descriptor; uint32_t identity; };
struct fn3_patch { uint64_t va; uint32_t stock, target; };
#include "fn3_layout.h"

#if !defined(FX_Z63_FN3_HOST)
extern const uint8_t fx_z63_fn3_report[] __attribute__((visibility("hidden")));
extern const uint8_t fx_z63_fn3_report_end[] __attribute__((visibility("hidden")));
#endif

static const uint8_t *report_bytes(uint32_t *size) {
#if defined(FX_Z63_FN3_HOST)
    *size = fx_test_fn3_report_size();
    return fx_test_fn3_report();
#else
    *size = (uint32_t)(fx_z63_fn3_report_end - fx_z63_fn3_report);
    return fx_z63_fn3_report;
#endif
}

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static uint32_t branch_to(uint64_t from, uint64_t to) {
    return 0x14000000u | ((uint32_t)(((int64_t)to - (int64_t)from) >> 2) & 0x03FFFFFFu);
}

static uint32_t rd32(uint64_t va) {
#if defined(FX_Z63_FN3_HOST)
    return fx_test_fn3_rd32(va);
#else
    return *(const volatile uint32_t *)(uintptr_t)va;
#endif
}

static int wr32(uint64_t va, uint32_t word) {
#if defined(FX_Z63_FN3_HOST)
    return fx_test_fn3_wr32(va, word);
#else
    return fx_card_boot_code_write((uintptr_t)va, &word, 4u) == FX_OK ? 0 : -1;
#endif
}

static int fn3_code_writable(uint64_t va, uint32_t bytes) {
#if defined(FX_Z63_FN3_HOST)
    return fx_test_fn3_writable(va, bytes);
#else
    return fx_card_boot_code_writable((uintptr_t)va, bytes);
#endif
}

static FxResult fn3_code_write(uint64_t va, const void *bytes, uint32_t size) {
#if defined(FX_Z63_FN3_HOST)
    return (FxResult)fx_test_fn3_code_write(va, bytes, size);
#else
    return fx_card_boot_code_write((uintptr_t)va, bytes, size);
#endif
}

static int cfg_enabled(void) {
#if defined(FX_Z63_FN3_HOST)
    return fx_test_fn3_cfg;
#else
    uint8_t flag = 0u;
    uint32_t actual = 0u;
    int32_t fd = fx_card_boot_open(0, FN3_CFG_PATH, FX_TEXT_READ);
    if (fd < 0)
        return 0;
    (void)fx_card_boot_read_native(0, fd, &flag, 1u, &actual);
    (void)fx_card_boot_close(0, fd);
    return actual == 1u && flag == (uint8_t)'1';
#endif
}

static uint64_t rd64(uint64_t va) {
    return (uint64_t)rd32(va) | ((uint64_t)rd32(va + 4u) << 32);
}

/* 0 = all zero, 1 = exactly `bytes`, -1 = anything else. */
static int cave_state(uint64_t va, const uint8_t *bytes, uint32_t size) {
    int zero = 1, same = 1;
    for (uint32_t off = 0u; off < size; off += 4u) {
        uint32_t cur = rd32(va + off);
        uint32_t want = (uint32_t)bytes[off] | ((uint32_t)bytes[off + 1u] << 8) |
                        ((uint32_t)bytes[off + 2u] << 16) | ((uint32_t)bytes[off + 3u] << 24);
        if (cur != 0u) zero = 0;
        if (cur != want) same = 0;
        if (!zero && !same) return -1;
    }
    return zero ? 0 : 1;
}

static int patches_state(const struct fn3_patch *p, uint32_t count, int *all_stock, int *all_ours) {
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t cur = rd32(p[i].va);
        if (cur != p[i].stock && cur != p[i].target) return -1;
        if (cur != p[i].stock) *all_stock = 0;
        if (cur != p[i].target) *all_ours = 0;
    }
    return 0;
}

static int page_state(const struct fn3_native_page *p, int *all_stock, int *all_ours) {
    uint64_t rows = rd64(p->address);
    uint64_t events = rd64(p->address + 8u);
    uint32_t count = rd32(p->address + 16u);
    if (rows == p->stock_rows && events == p->stock_events && count == p->stock_count)
        { *all_ours = 0; return 0; }
    if (rows == p->fn3_rows && events == p->fn3_events && count == p->fn3_count) {
        *all_stock = 0;
        return 0;
    }
    return -1;
}

/* The three CSM pages must be closed: their live descriptor is still the
 * stock one and no child surface is attached. */
static int pages_closed(void) {
    for (uint32_t i = 0u; i < COUNT(fn3_native_windows); ++i) {
        const struct fn3_native_window *w = &fn3_native_windows[i];
        if (rd64(w->address) != w->descriptor ||
            rd32(w->address + 0x10u) != w->identity ||
            rd64(w->address + 0x40u) != 0u ||
            rd64(w->address + 0x48u) != 0u)
            return 0;
    }
    return 1;
}

/* Full read-only gate. Returns 0 (stock), 1 (Fn3 live), 2 (mixed but every
 * gated word is either stock or ours) or -1. */
static int inspect(int *hooks_live, int *tables_stock) {
    int stock = 1, ours = 1;
    if (rd32(FN3_HOOK - 4u) != 0xF9400400u) return -1;
    if (patches_state(fn3_native_patches, COUNT(fn3_native_patches), &stock, &ours) != 0)
        return -1;
    *tables_stock = stock;
    if (patches_state(fn3_native_entry, COUNT(fn3_native_entry), &stock, &ours) != 0)
        return -1;
    if (!fn3_code_writable(FN3_CAVE, 0x100u)) return -1;
    uint32_t report_size;
    const uint8_t *report = report_bytes(&report_size);
    int resident = cave_state(FN3_CAVE, report, report_size - 8u);
    if (resident < 0) return -1;
    if (resident) stock = 0;
    else ours = 0;
    for (uint32_t i = 0u; i < COUNT(fn3_native_blobs); ++i) {
        const struct fn3_native_blob *blob = &fn3_native_blobs[i];
        if (!fn3_code_writable(blob->address, blob->size)) return -1;
        int state = cave_state(blob->address, blob->bytes, blob->size);
        if (state < 0) return -1;
        if (state) stock = 0;
        else ours = 0;
    }
    for (uint32_t i = 0u; i < COUNT(fn3_native_pages); ++i)
        if (page_state(&fn3_native_pages[i], &stock, &ours) != 0) return -1;
    const uint32_t hook = rd32(FN3_HOOK);
    *hooks_live = hook == branch_to(FN3_HOOK, FN3_CAVE);
    if (!*hooks_live && hook != FN3_HOOK_STOCK) return -1;
    if (*hooks_live) stock = 0;
    else ours = 0;
    const uint64_t literal = rd64(FN3_CAVE + report_size - 8u);
    if (*hooks_live && literal == 0u) return -1;
    return stock ? 0 : (ours ? 1 : 2);
}

static void publish_pages(int enable) {
    for (uint32_t i = 0u; i < COUNT(fn3_native_pages); ++i) {
        const struct fn3_native_page *p = &fn3_native_pages[i];
#if defined(FX_Z63_FN3_HOST)
        fx_test_fn3_wr32(p->address + 16u, enable ? p->fn3_count : p->stock_count);
        fx_test_fn3_wr32(p->address, (uint32_t)(enable ? p->fn3_rows : p->stock_rows));
        fx_test_fn3_wr32(p->address + 4u,
                         (uint32_t)((enable ? p->fn3_rows : p->stock_rows) >> 32));
        fx_test_fn3_wr32(p->address + 8u, (uint32_t)(enable ? p->fn3_events : p->stock_events));
        fx_test_fn3_wr32(p->address + 12u,
                         (uint32_t)((enable ? p->fn3_events : p->stock_events) >> 32));
#else
        volatile uint64_t *fields = (volatile uint64_t *)(uintptr_t)p->address;
        if (!enable)
            *(volatile uint32_t *)(uintptr_t)(p->address + 16u) = p->stock_count;
        fields[0] = enable ? p->fn3_rows : p->stock_rows;
        fields[1] = enable ? p->fn3_events : p->stock_events;
        if (enable)
            *(volatile uint32_t *)(uintptr_t)(p->address + 16u) = p->fn3_count;
#endif
    }
}

static int write_patches(const struct fn3_patch *p, uint32_t count, int to_target) {
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t want = to_target ? p[i].target : p[i].stock;
        if (rd32(p[i].va) != want && (wr32(p[i].va, want) != 0 || rd32(p[i].va) != want))
            return -1;
    }
    return 0;
}

static int write_blob(uint64_t va, const uint8_t *bytes, uint32_t size) {
    if (fn3_code_write(va, bytes, size) != FX_OK &&
        cave_state(va, bytes, size) != 1) {
        for (uint32_t off = 0u; off < size; off += 4u) {
            uint32_t word = (uint32_t)bytes[off] | ((uint32_t)bytes[off + 1u] << 8) |
                            ((uint32_t)bytes[off + 2u] << 16) | ((uint32_t)bytes[off + 3u] << 24);
            if (wr32(va + off, word) != 0) return -1;
        }
    }
    return cave_state(va, bytes, size) == 1 ? 0 : -1;
}

static void set_state(FxZ63PortState *port, int state) {
    atomic_store_explicit(&port->fn3_state, (uint32_t)state, memory_order_release);
    port->fn3_applied = state == 1u;
}

static void apply(FxZ63PortState *port, int enable) {
    int hooks_live = 0;
    int tables_stock = 1;
    int state = inspect(&hooks_live, &tables_stock);
    if (state < 0) {
        set_state(port, FX_Z63_FN3_ERR_PREIMAGE);
        return;
    }
    if (!enable) {
        if (state == 0 && !hooks_live) {
            port->fn3_report[0] = 0u;
            port->fn3_report[1] = 0u;
            set_state(port, FX_Z63_FN3_OFF);
            return;
        }
        /* The report filter stays resident so an in-flight callback is still
         * valid; it is disabled by its flag, then the entry hooks are undone. */
        port->fn3_report[0] = 0u;
        port->fn3_report[1] = 0u;
        if (hooks_live && wr32(FN3_HOOK, FN3_HOOK_STOCK) != 0) {
            set_state(port, FX_Z63_FN3_ERR_WRITE);
            return;
        }
        if (write_patches(fn3_native_entry, COUNT(fn3_native_entry), 0) != 0 ||
            write_patches(fn3_native_patches, COUNT(fn3_native_patches), 0) != 0) {
            set_state(port, FX_Z63_FN3_ERR_WRITE);
            return;
        }
        publish_pages(0);
        set_state(port, FX_Z63_FN3_OFF);
        return;
    }
    if (state == 1) {
        port->fn3_report[0] = 1u;
        set_state(port, FX_Z63_FN3_ON);
        return;
    }
    /* A leftover report blob or cave is harmless while the entry hooks are
     * not live; only stock tables and closed pages may be re-armed. */
    if (hooks_live || !tables_stock || !pages_closed()) {
        set_state(port, FX_Z63_FN3_ERR_PAGE);
        return;
    }
    uint32_t report_size;
    const uint8_t *report = report_bytes(&report_size);
    if (fn3_code_write(FN3_CAVE, report, report_size) != FX_OK) {
        set_state(port, FX_Z63_FN3_ERR_CAVE);
        return;
    }
    /* Point the filter's state literal at ordinary RAM; the cave page itself
     * is not writable by the stock consumer. */
    const uint64_t state_va = (uint64_t)(uintptr_t)&port->fn3_report[0];
    if (fn3_code_write(FN3_CAVE + report_size - 8u, &state_va, 8u) != FX_OK) {
        set_state(port, FX_Z63_FN3_ERR_CAVE);
        return;
    }
    for (uint32_t i = 0u; i < COUNT(fn3_native_blobs); ++i) {
        const struct fn3_native_blob *blob = &fn3_native_blobs[i];
        if (write_blob(blob->address, blob->bytes, blob->size) != 0) {
            set_state(port, FX_Z63_FN3_ERR_CAVE);
            return;
        }
    }
    if (write_patches(fn3_native_patches, COUNT(fn3_native_patches), 1) != 0) {
        (void)write_patches(fn3_native_patches, COUNT(fn3_native_patches), 0);
        set_state(port, FX_Z63_FN3_ERR_WRITE);
        return;
    }
    if (write_patches(fn3_native_entry, COUNT(fn3_native_entry), 1) != 0) {
        (void)write_patches(fn3_native_entry, COUNT(fn3_native_entry), 0);
        (void)write_patches(fn3_native_patches, COUNT(fn3_native_patches), 0);
        set_state(port, FX_Z63_FN3_ERR_WRITE);
        return;
    }
    port->fn3_report[0] = 1u;
    port->fn3_report[1] = 0u;
    if (wr32(FN3_HOOK, branch_to(FN3_HOOK, FN3_CAVE)) != 0) {
        port->fn3_report[0] = 0u;
        (void)write_patches(fn3_native_entry, COUNT(fn3_native_entry), 0);
        (void)write_patches(fn3_native_patches, COUNT(fn3_native_patches), 0);
        set_state(port, FX_Z63_FN3_ERR_WRITE);
        return;
    }
    publish_pages(1);
    set_state(port, FX_Z63_FN3_ON);
}

void fx_z63_fn3_boot(FxZ63PortState *port) {
    if (!port) return;
    apply(port, cfg_enabled());
}

void fx_z63_fn3_restore(FxZ63PortState *port) {
    if (!port) return;
    apply(port, 0);
}
