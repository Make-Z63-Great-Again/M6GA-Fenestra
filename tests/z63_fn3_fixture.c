#define FX_Z63_FN3_HOST 1
#include "../src/platform/z63_c201/fn3.h"
#include "../src/platform/z63_c201/fn3.c"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void *fx_memset(void *dst, int value, size_t bytes) { return __builtin_memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return __builtin_memcpy(dst, src, bytes); }
int fx_memcmp(const void *left, const void *right, size_t bytes) {
    return __builtin_memcmp(left, right, bytes);
}

/* Sparse firmware word map: stock value -> patched value. A word is "known"
 * once seeded; code pages read back what was written through the alias. */
#define SLOTS 4096
static struct { uint64_t va; uint32_t word; } cells[SLOTS];
static uint32_t cell_count;
static uint32_t writes;
static int64_t fail_write_at = -1;
static uint8_t cave[0x2100];
static int cave_writable = 1;
int fx_test_fn3_cfg;
static uint8_t cfg_file[64];
static uint32_t cfg_bytes;
static int cfg_write_fail;
static uint32_t photo_set_calls;
static uint32_t photo_set_keys[3];
static uint32_t photo_set_values[3];

/* The real filter is AArch64 assembly; the host build only needs a blob of
 * the same shape (multiple of 8, trailing 8-byte state literal). */
static const uint8_t report_blob[200] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
};
const uint8_t *fx_test_fn3_report(void) { return report_blob; }
uint32_t fx_test_fn3_report_size(void) { return sizeof(report_blob); }
static uint32_t *find(uint64_t va) {
    for (uint32_t i = 0u; i < cell_count; ++i)
        if (cells[i].va == va) return &cells[i].word;
    assert(cell_count < SLOTS);
    cells[cell_count].va = va;
    cells[cell_count].word = 0u;
    return &cells[cell_count++].word;
}

void fx_test_fn3_seed(uint64_t va, uint32_t word) { *find(va) = word; }
void fx_test_fn3_fail_write(int64_t nth) { fail_write_at = nth; }
uint32_t fx_test_fn3_writes(void) { return writes; }
void fx_test_fn3_cave_readonly(void) { cave_writable = 0; }
uint32_t fx_test_fn3_word(uint64_t va) {
    for (uint32_t i = 0u; i < cell_count; ++i)
        if (cells[i].va == va) return cells[i].word;
    return 0u;
}

static int in_cave(uint64_t va, uint32_t bytes) {
    return va >= 0x416F5F00ULL && va + bytes <= 0x416F8000ULL;
}

uint32_t fx_test_fn3_rd32(uint64_t va) {
    if (in_cave(va, 4u)) {
        uint32_t word;
        memcpy(&word, cave + (va - 0x416F5F00ULL), 4u);
        return word;
    }
    return fx_test_fn3_word(va);
}

int fx_test_fn3_wr32(uint64_t va, uint32_t word) {
    if (fail_write_at == (int64_t)writes++) return -1;
    if (in_cave(va, 4u)) {
        if (!cave_writable) return -1;
        memcpy(cave + (va - 0x416F5F00ULL), &word, 4u);
        return 0;
    }
    *find(va) = word;
    return 0;
}

int fx_test_fn3_writable(uint64_t va, uint32_t bytes) {
    return cave_writable && in_cave(va, bytes);
}

int fx_test_fn3_code_write(uint64_t va, const void *bytes, uint32_t size) {
    if (fail_write_at == (int64_t)writes++) return FX_IO;
    if (!cave_writable || !in_cave(va, size)) return FX_CAPABILITY;
    memcpy(cave + (va - 0x416F5F00ULL), bytes, size);
    return FX_OK;
}

static FxZ63PortState port;

uint32_t fx_test_fn3_cfg_read(uint8_t *out, uint32_t capacity) {
    if (!out || cfg_bytes == 0u || capacity < cfg_bytes) return 0u;
    memcpy(out, cfg_file, cfg_bytes);
    return cfg_bytes;
}

int fx_test_fn3_cfg_write(const uint8_t *data, uint32_t bytes) {
    if (cfg_write_fail || !data || bytes > sizeof(cfg_file)) return -1;
    memcpy(cfg_file, data, bytes);
    cfg_bytes = bytes;
    return 0;
}

FxZ63PortState *fx_test_fn3_port_state(void) { return &port; }

uint32_t fx_test_fn3_photo_setting_set(uint32_t key, uint32_t value) {
    if (photo_set_calls < 3u) {
        photo_set_keys[photo_set_calls] = key;
        photo_set_values[photo_set_calls] = value;
    }
    ++photo_set_calls;
    return 1u;
}

static int state_now(void) {
    return (int32_t)atomic_load_explicit(&port.fn3_state, memory_order_acquire);
}

static void seed_stock(void) {
    memset(cells, 0, sizeof(cells));
    cell_count = 0u;
    memset(cave, 0, sizeof(cave));
    writes = 0u;
    fail_write_at = -1;
    cave_writable = 1;
    memset(&port, 0, sizeof(port));
    atomic_init(&port.fn3_state, FX_Z63_FN3_OFF);
    atomic_init(&port.fn3_cfg_lock, 0u);
    photo_set_calls = 0u;
    memset(photo_set_keys, 0, sizeof(photo_set_keys));
    memset(photo_set_values, 0, sizeof(photo_set_values));
    for (uint32_t i = 0u; i < COUNT(fn3_native_patches); ++i)
        fx_test_fn3_seed(fn3_native_patches[i].va, fn3_native_patches[i].stock);
    for (uint32_t i = 0u; i < COUNT(fn3_native_entry); ++i)
        fx_test_fn3_seed(fn3_native_entry[i].va, fn3_native_entry[i].stock);
    for (uint32_t i = 0u; i < COUNT(fn3_native_pages); ++i) {
        const struct fn3_native_page *p = &fn3_native_pages[i];
        fx_test_fn3_seed(p->address, (uint32_t)p->stock_rows);
        fx_test_fn3_seed(p->address + 4u, (uint32_t)(p->stock_rows >> 32));
        fx_test_fn3_seed(p->address + 8u, (uint32_t)p->stock_events);
        fx_test_fn3_seed(p->address + 12u, (uint32_t)(p->stock_events >> 32));
        fx_test_fn3_seed(p->address + 16u, p->stock_count);
    }
    for (uint32_t i = 0u; i < COUNT(fn3_native_windows); ++i) {
        const struct fn3_native_window *w = &fn3_native_windows[i];
        fx_test_fn3_seed(w->address, (uint32_t)w->descriptor);
        fx_test_fn3_seed(w->address + 4u, (uint32_t)(w->descriptor >> 32));
        fx_test_fn3_seed(w->address + 0x10u, w->identity);
    }
    fx_test_fn3_seed(0x40D2BD90ULL, 0xF9400400u);
    fx_test_fn3_seed(0x40D2BD94ULL, FN3_HOOK_STOCK);
}

static int all(const struct fn3_patch *p, uint32_t count, int target) {
    for (uint32_t i = 0u; i < count; ++i)
        if (fx_test_fn3_word(p[i].va) != (target ? p[i].target : p[i].stock)) return 0;
    return 1;
}

static int pages_are(int target) {
    for (uint32_t i = 0u; i < COUNT(fn3_native_pages); ++i) {
        const struct fn3_native_page *p = &fn3_native_pages[i];
        uint64_t rows = target ? p->fn3_rows : p->stock_rows;
        uint64_t events = target ? p->fn3_events : p->stock_events;
        if (fx_test_fn3_word(p->address) != (uint32_t)rows ||
            fx_test_fn3_word(p->address + 4u) != (uint32_t)(rows >> 32) ||
            fx_test_fn3_word(p->address + 8u) != (uint32_t)events ||
            fx_test_fn3_word(p->address + 12u) != (uint32_t)(events >> 32) ||
            fx_test_fn3_word(p->address + 16u) != (target ? p->fn3_count : p->stock_count))
            return 0;
    }
    return 1;
}

static void cave_report(uint8_t *out) {
    uint32_t size = fx_test_fn3_report_size();
    memcpy(out, cave + (FN3_CAVE - 0x416F5F00ULL), size);
}

int main(void) {
    uint8_t report[0x100];
    uint32_t report_size = fx_test_fn3_report_size();

    /* Disabled by config: the menu projection is live, but the report hook is disarmed. */
    seed_stock();
    fx_test_fn3_cfg = 0;
    cfg_file[0] = (uint8_t)'0';
    cfg_bytes = 1u;
    /* APP_READY is required before assignments may touch the card. */
    fx_z63_fn3_setting_observe(FN3_KEY_F2, 0x1234u);
    assert(cfg_bytes == 1u && cfg_file[0] == (uint8_t)'0' &&
           port.fn3_cfg_save_count == 0u && port.fn3_cfg_ready == 0u);
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_OFF && port.fn3_applied == 0u);
    assert(all(fn3_native_patches, COUNT(fn3_native_patches), 1));
    assert(all(fn3_native_entry, COUNT(fn3_native_entry), 1) && pages_are(1));
    assert(fx_test_fn3_word(0x40D2BD94ULL) == branch_to(0x40D2BD94ULL, FN3_CAVE));
    assert(port.fn3_report[0] == 0u && port.fn3_applied == 0u && writes != 0u);
    cfg_bytes = 0u;
    /* Enabled: report filter, blobs, tables, then the entry hooks last. */
    seed_stock();
    fx_test_fn3_cfg = 1;
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ON && port.fn3_applied == 1u);
    assert(port.fn3_report[0] == 1u);
    assert(all(fn3_native_patches, COUNT(fn3_native_patches), 1));
    assert(all(fn3_native_entry, COUNT(fn3_native_entry), 1) && pages_are(1));
    assert(fx_test_fn3_word(0x40D2BD94ULL) == branch_to(0x40D2BD94ULL, FN3_CAVE));
    fx_z63_fn3_setting_observe(FN3_KEY_F2, 0x1234u);
    fx_z63_fn3_setting_observe(FN3_KEY_F3, 0x5678u);
    fx_z63_fn3_setting_observe(FN3_KEY_G2, 0x9abcu);
    assert(cfg_bytes == 28u && port.fn3_cfg_save_count == 3u && port.fn3_cfg_save_rc == 0u);
    assert(port.fn3_cfg_enabled == 1u && port.fn3_cfg_valid_mask == 7u);
    /* Power cycle reloads all three assignments and re-applies the saved values. */
    seed_stock();
    fx_test_fn3_cfg = 0;
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ON && port.fn3_applied == 1u);
    assert(port.fn3_cfg_enabled == 1u && port.fn3_cfg_valid_mask == 7u);
    assert(port.fn3_cfg_values[0] == 0x1234u && port.fn3_cfg_values[1] == 0x5678u &&
           port.fn3_cfg_values[2] == 0x9abcu);
    assert(photo_set_calls == 3u && photo_set_keys[0] == FN3_KEY_F2 &&
           photo_set_keys[1] == FN3_KEY_F3 && photo_set_keys[2] == FN3_KEY_G2);
    assert(photo_set_values[0] == 0x1234u && photo_set_values[1] == 0x5678u &&
           photo_set_values[2] == 0x9abcu);
    /* A failed store reports the error and never pretends it was persisted. */
    seed_stock();
    fx_test_fn3_cfg = 0;
    fx_z63_fn3_boot(&port);
    cfg_write_fail = 1;
    fx_z63_fn3_setting_observe(FN3_KEY_F2, 0x4321u);
    assert(port.fn3_cfg_save_count == 0u && port.fn3_cfg_save_rc == 1u);
    assert(fx_z63_fn3_save_diag()->step == 3u && fx_z63_fn3_save_diag()->rc == 1u);
    assert(cfg_bytes == 28u && memcmp(cfg_file, "FXF31", 5u) == 0);
    assert(port.fn3_cfg_enabled == 1u && port.fn3_cfg_valid_mask == 7u &&
           port.fn3_cfg_values[0] == 0x1234u && port.fn3_report[0] == 1u &&
           state_now() == FX_Z63_FN3_ON);
    cfg_write_fail = 0;
    cave_report(report);
    assert(memcmp(report, fx_test_fn3_report(), report_size - 8u) == 0);
    uint64_t literal;
    memcpy(&literal, report + report_size - 8u, 8u);
    assert(literal == (uint64_t)(uintptr_t)&port.fn3_report[0]);

    /* Idempotent re-entry keeps everything live and writes nothing more. */
    writes = 0u;
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ON && writes == 0u);

    /* Restore returns every word to stock and leaves the filter disarmed. */
    fx_z63_fn3_restore(&port);
    assert(state_now() == FX_Z63_FN3_OFF && port.fn3_applied == 0u);
    assert(all(fn3_native_patches, COUNT(fn3_native_patches), 0));
    assert(all(fn3_native_entry, COUNT(fn3_native_entry), 0) && pages_are(0));
    assert(fx_test_fn3_word(0x40D2BD94ULL) == FN3_HOOK_STOCK);
    assert(port.fn3_report[0] == 0u);

    /* Fail closed: one foreign table word, one foreign entry word, a foreign
     * hook preimage, a busy page, a read-only cave and a mid-install write
     * failure. None may leave the entry hooks live. */
    seed_stock();
    fx_test_fn3_cfg = 1;
    fx_test_fn3_seed(fn3_native_patches[7].va, 0xDEADBEEFu);
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ERR_PREIMAGE && writes == 0u);
    assert(all(fn3_native_entry, COUNT(fn3_native_entry), 0) && pages_are(0));

    seed_stock();
    fx_test_fn3_seed(fn3_native_entry[1].va, 0xDEADBEEFu);
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ERR_PREIMAGE && writes == 0u);

    seed_stock();
    fx_test_fn3_seed(0x40D2BD90ULL, 0xDEADBEEFu);
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ERR_PREIMAGE && writes == 0u);

    seed_stock();
    fx_test_fn3_seed(fn3_native_windows[2].address + 0x40u, 1u);
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ERR_PAGE && writes == 0u);

    seed_stock();
    fx_test_fn3_cave_readonly();
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ERR_PREIMAGE && writes == 0u);

    seed_stock();
    fx_test_fn3_fail_write((int64_t)COUNT(fn3_native_patches) / 2);
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ERR_WRITE);
    assert(all(fn3_native_entry, COUNT(fn3_native_entry), 0) && pages_are(0));
    assert(fx_test_fn3_word(0x40D2BD94ULL) == FN3_HOOK_STOCK);
    assert(port.fn3_report[0] == 0u);
    /* The refused install is re-run cleanly after the fault clears. */
    fail_write_at = -1;
    fx_z63_fn3_boot(&port);
    assert(state_now() == FX_Z63_FN3_ON);

    puts("z63 fn3: stock gate, install order, restore, fail-closed: PASS");
    return 0;
}
