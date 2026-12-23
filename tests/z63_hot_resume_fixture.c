/* Host model of a C2.01 power-off that is cancelled.
 *
 * Runs the production port.c, startup.c, activation.c, module_worker.c,
 * card_port_install.c and hot_resume.c. Stock RAM is one memfd: a code page the
 * Port takes over really is remapped to a heap copy and back. The Loader's ev-8
 * handler, the stock state words, the card and the RTOS tasks are modelled; the
 * camera's timing, its task scheduler and its real power-off are not. */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "card_boot_native.h"
#include "platform/z63_c201/port.h"
#include "platform/z63_c201/task.h"
#include "platform/z63_c201/module_session.h"
#include "platform/z63_c201/module_worker.h"
#include "platform/z63_c201/boot_package_cache.h"
#include "platform/z63_c201/boot_timing.h"
#include "platform/z63_c201/catalog.h"
#include "platform/z63_c201/hot_resume.h"
#include "fenestra_startup.h"
#include "fenestra_startup_files.h"

#define SCALE 10u /* model ms per real 0.1 ms */
#define PAGE 4096u
#define CODE_BASE UINT64_C(0x40000000)
#define CODE_BYTES UINT64_C(0x02000000)
#define HEAP_BASE UINT64_C(0x500000000)
#define HEAP_BYTES UINT64_C(0x08000000)
#define ALIAS_BASE UINT64_C(0x70000000)
#define CONTROL ((volatile uint8_t *)(uintptr_t)FX_BOOT_CONTROL_ADDRESS)
#define CTRL32(o) (*(_Atomic uint32_t *)(uintptr_t)(FX_BOOT_CONTROL_ADDRESS + (o)))
#define ARENA UINT64_C(0x401a0000)
#define SYSTEM_PAGE UINT64_C(0xa035ce000)
#define SYS32(o) (*(_Atomic uint32_t *)(uintptr_t)(UINT64_C(0xa035cef28) + (o)))
#define SYS8(o) (*(_Atomic uint8_t *)(uintptr_t)(UINT64_C(0xa035cef28) + (o)))
#define MENU_ROOT (*(_Atomic uint64_t *)(uintptr_t)UINT64_C(0x41f00000))
#define STOCK_ROOT UINT64_C(0x1122334455667788)
#define SITE_DISPATCH UINT64_C(0x40d66ef0)
#define SITE_A UINT64_C(0x40d70010)
#define SITE_B UINT64_C(0x410a1be4)
#define PLUGINS 23u

static void die(const char *file, int line, const char *format, ...) {
    va_list args;
    va_start(args, format);
    fprintf(stderr, "%s:%d: ", file, line);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
    _exit(1);
}
#define CHECK(x) do { if (!(x)) die(__FILE__, __LINE__, "%s", #x); } while (0)
#define EQUAL(a, b) do { unsigned long long a_ = (a), b_ = (b); \
    if (a_ != b_) die(__FILE__, __LINE__, "%s=%llu, expected %llu", #a, a_, b_); } while (0)

/* ---- clock, tasks ------------------------------------------------------- */
static uint64_t clock_start;
static _Atomic uint64_t clock_jump;
static uint64_t real_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
uint64_t fx_card_boot_clock_ms(void *unused) {
    (void)unused;
    return 1000u + (real_us() - clock_start) * SCALE / 1000u + atomic_load(&clock_jump);
}
FxResult fx_card_boot_wait_ms(void *unused, uint32_t ms) {
    (void)unused;
    usleep(ms * 1000u / SCALE);
    return FX_OK;
}
typedef struct { void (*entry)(void *); void *context; pthread_t thread; uint8_t *stack; uint32_t bytes; } Task;
static Task tasks[128];
static _Atomic uint32_t task_count, tasks_ended, fail_resume;
static void *task_main(void *p) {
    Task *task = p;
    task->entry(task->context);
    atomic_fetch_add(&tasks_ended, 1u);
    return 0;
}
FxResult fx_z63_task_create(FxZ63TaskScope *scope, void (*entry)(void *), void *context, void *stack,
                            uint32_t bytes, uint32_t priority, uint32_t processor, uint32_t affinity) {
    (void)priority; (void)processor; (void)affinity;
    const uint32_t id = atomic_fetch_add(&task_count, 1u);
    CHECK(id < 128u);
    /* The thread runs on its own host stack; the model stack must stay intact. */
    memset(stack, 0xa5, bytes);
    tasks[id] = (Task){.entry = entry, .context = context, .stack = stack, .bytes = bytes};
    scope->id = (int32_t)id + 1;
    scope->phase = FX_Z63_TASK_CREATED;
    return FX_OK;
}
FxResult fx_z63_task_resume(FxZ63TaskScope *scope) {
    CHECK(scope->id > 0 && scope->phase == FX_Z63_TASK_CREATED);
    scope->phase = FX_Z63_TASK_RUNNING;
    Task *task = &tasks[scope->id - 1];
    if (atomic_exchange(&fail_resume, 0u)) return FX_IO;
    CHECK(!pthread_create(&task->thread, 0, task_main, task));
    return FX_OK;
}
static void check_stacks(void) {
    const uint32_t n = atomic_load(&task_count);
    for (uint32_t i = 0u; i < n; ++i)
        for (uint32_t j = 0u; j < tasks[i].bytes; ++j)
            if (tasks[i].stack[j] != 0xa5) die(__FILE__, __LINE__, "stack of task %u written at %u", i, j);
}

/* ---- memory: stock heap, pages, aliases --------------------------------- */
static int ram;
static pthread_mutex_t heap_mutex = PTHREAD_MUTEX_INITIALIZER, map_mutex = PTHREAD_MUTEX_INITIALIZER;
typedef struct { uint8_t *p; uint32_t bytes, live; } Block;
static Block heap[4096];
static uint32_t heap_blocks;
static uint64_t heap_top, heap_live;
static uint32_t heap_calls;
static void *native_allocate(uint32_t bytes) {
    pthread_mutex_lock(&heap_mutex);
    CHECK(heap_blocks < 4096u && heap_top + bytes + 64u < HEAP_BYTES);
    uint8_t *p = (uint8_t *)(uintptr_t)(HEAP_BASE + heap_top);
    heap[heap_blocks++] = (Block){p, bytes, 1u};
    heap_top += (bytes + 31u) & ~15u;
    heap_live += bytes;
    ++heap_calls;
    pthread_mutex_unlock(&heap_mutex);
    memset(p, 0xcd, bytes);
    return p;
}
static void native_free(void *p) {
    pthread_mutex_lock(&heap_mutex);
    uint32_t i = 0u;
    while (i < heap_blocks && !(heap[i].p == p && heap[i].live)) ++i;
    CHECK(i < heap_blocks);
    heap[i].live = 0u;
    heap_live -= heap[i].bytes;
    memset(p, 0xdd, heap[i].bytes);
    pthread_mutex_unlock(&heap_mutex);
}
void *fx_card_boot_allocate(void *unused, uint32_t bytes) {
    (void)unused;
    void *p = fx_hot_heap_reuse(bytes);
    if (p) return p;
    p = native_allocate(bytes);
    fx_hot_heap_note(p, bytes);
    return p;
}
void fx_card_boot_release(void *unused, void *p) {
    (void)unused;
    if (!p) return;
    fx_hot_heap_forget(p);
    native_free(p);
}

/* These two tables model Port variables of card_boot_native.c: they are part of
 * the image that a resume resets. */
#pragma clang section bss = "port_bss"
static struct { uint64_t page; uint32_t restored; } page_undo[64];
static uint32_t page_undo_count;
#pragma clang section bss = ""
static uint64_t code_offset[CODE_BYTES / PAGE]; /* memfd offset behind each page */
static uint8_t alias_mapped[1024];
static _Atomic uint32_t fail_page_restore;

/* A power-off injected at an exact point of the reinstall. */
static void race(uint32_t point);
enum { AT_CARD = 1, AT_INSTALL, AT_CODE_PAGE, AT_ATTACH };
static void map_page(uint64_t va, uint64_t offset) {
    CHECK(mmap((void *)(uintptr_t)va, PAGE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, ram,
               (off_t)offset) != MAP_FAILED);
}
FxResult fx_card_boot_ensure_ddr_copy(uintptr_t address, uint32_t bytes, uint32_t executable) {
    (void)executable;
    race(AT_CODE_PAGE);
    CHECK(bytes == PAGE && !(address & 4095u));
    for (uint32_t i = 0u; i < page_undo_count; ++i)
        if (page_undo[i].page == address) return page_undo[i].restored ? FX_INTERRUPTED : FX_OK;
    CHECK(page_undo_count < 64u);
    uint8_t *raw = fx_card_boot_allocate(0, 2u * PAGE - 1u);
    uint64_t copy = ((uintptr_t)raw + 4095u) & ~UINT64_C(4095);
    memcpy((void *)(uintptr_t)copy, (void *)address, PAGE);
    pthread_mutex_lock(&map_mutex);
    code_offset[(address - CODE_BASE) / PAGE] = CODE_BYTES + (copy - HEAP_BASE);
    map_page(address, CODE_BYTES + (copy - HEAP_BASE));
    pthread_mutex_unlock(&map_mutex);
    page_undo[page_undo_count].page = address;
    page_undo[page_undo_count++].restored = 0u;
    return FX_OK;
}
FxResult fx_card_boot_restore_code_pages(void) {
    if (atomic_load(&fail_page_restore)) return FX_IO;
    for (uint32_t i = 0u; i < page_undo_count; ++i) {
        const uint64_t page = page_undo[i].page;
        if (page_undo[i].restored) continue;
        pthread_mutex_lock(&map_mutex);
        code_offset[(page - CODE_BASE) / PAGE] = page - CODE_BASE;
        map_page(page, page - CODE_BASE);
        pthread_mutex_unlock(&map_mutex);
        page_undo[i].restored = 1u;
    }
    return FX_OK;
}
FxResult fx_card_boot_map_alias_raw(uintptr_t address, uintptr_t alias) {
    const uint32_t slot = (uint32_t)((alias - ALIAS_BASE) / PAGE);
    CHECK(slot < 1024u);
    if (alias_mapped[slot]) return FX_BUSY;
    pthread_mutex_lock(&map_mutex);
    map_page(alias, code_offset[(address - CODE_BASE) / PAGE]);
    pthread_mutex_unlock(&map_mutex);
    alias_mapped[slot] = 1u;
    return FX_OK;
}
FxResult fx_card_boot_map_alias(uintptr_t a, uintptr_t b) { return fx_card_boot_map_alias_raw(a, b); }
FxResult fx_card_boot_unmap_alias_raw(uintptr_t alias) {
    const uint32_t slot = (uint32_t)((alias - ALIAS_BASE) / PAGE);
    CHECK(slot && slot < 1024u && alias_mapped[slot]);
    CHECK(mmap((void *)alias, PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != MAP_FAILED);
    alias_mapped[slot] = 0u;
    return FX_OK;
}
FxResult fx_card_boot_unmap_alias(uintptr_t alias) { return fx_card_boot_unmap_alias_raw(alias); }
FxResult fx_card_boot_ensure_alias(uintptr_t address, uintptr_t alias) {
    if (address == FX_BOOT_CONTROL_ADDRESS && alias == ALIAS_BASE) return FX_OK;
    return fx_card_boot_map_alias_raw(address, alias);
}
uintptr_t fx_card_boot_active_alias(void) { return ALIAS_BASE; }
int fx_card_boot_control_ready(void) { return 1; }
static _Atomic uint32_t system_unreadable;
uint64_t fx_card_boot_translation(uintptr_t address, uint32_t write) {
    (void)write;
    if (address == SYSTEM_PAGE) return atomic_load(&system_unreadable);
    if (address >= CODE_BASE && address < CODE_BASE + CODE_BYTES) return 0u;
    return !(address >= ALIAS_BASE && address < ALIAS_BASE + 1024u * PAGE &&
             alias_mapped[(address - ALIAS_BASE) / PAGE]);
}
void fx_card_boot_clean(uintptr_t a, uint32_t b) { (void)a; (void)b; }
void fx_card_boot_clean_poc(uintptr_t a, uint32_t b) { (void)a; (void)b; }
void fx_card_boot_invalidate_tlb(void) {}
void fx_card_boot_sync_instructions(void) {}
int fx_card_boot_safe_key_held(void) { return 0; }
FxCardMountState fx_card_boot_mount_state(void *unused) {
    (void)unused;
    const uint32_t v = atomic_load(&CTRL32(48));
    return v == 1u ? FX_CARD_MOUNT_READY : v ? FX_CARD_MOUNT_FAILED : FX_CARD_MOUNT_PENDING;
}

static _Atomic uint32_t race_at, race_request_only, race_hit;

/* ---- card --------------------------------------------------------------- */
static _Atomic uint32_t card_digest = 7u, card_opens, card_open_while_away, card_writes;
static _Atomic uint32_t with_package = 1u;
static char bootrec[4096];
static _Atomic uint32_t bootrec_writes;
static int card_usable(void) { return atomic_load(&SYS32(0x90)) == 2u; }
int32_t fx_card_boot_open(void *unused, const char *path, uint32_t mode) {
    (void)unused; (void)mode;
    atomic_fetch_add(&card_opens, 1u);
    if (!card_usable()) { atomic_fetch_add(&card_open_while_away, 1u); return -1; }
    return strstr(path, "BOOTPKG") && atomic_load(&with_package) ? 3 : -1;
}
uint32_t fx_card_boot_read_native(void *unused, int32_t fd, void *out, uint32_t bytes, uint32_t *actual) {
    (void)unused;
    CHECK(fd == 3);
    race(AT_CARD);
    memset(out, 0, bytes);
    if (bytes >= 104u) memset((uint8_t *)out + 72, (int)atomic_load(&card_digest), 32u);
    *actual = bytes;
    return 0u;
}
uint32_t fx_card_boot_close(void *unused, int32_t fd) { (void)unused; (void)fd; return 0u; }
int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attributes) {
    (void)flags; (void)attributes;
    CHECK(card_usable());
    CHECK(strstr(path, "BOOTREC"));
    return 4;
}
extern int fx_card_port_boot_aborted(void);
uint32_t fx_z63_journal_native_remove(const char *path) { (void)path; atomic_fetch_add(&card_writes, 1u); return 0u; }
uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes, uint32_t *done, void *arg) {
    (void)arg;
    CHECK(fd == 4 && bytes < sizeof(bootrec));
    memcpy(bootrec, data, bytes);
    bootrec[bytes] = 0;
    *done = bytes;
    atomic_fetch_add(&card_writes, 1u);
    atomic_fetch_add(&bootrec_writes, 1u);
    return 0u;
}

/* ---- package and catalogue ---------------------------------------------- */
static _Atomic uint32_t plugin_count = PLUGINS, holders_live, collect_delay_ms;
static uint8_t package_bytes[PLUGINS][4096];
static FxBootPackageEntry package_entries[PLUGINS];
static FxDiscoveredModule inventory_entries[PLUGINS];
static char plugin_names[PLUGINS][16];
static const char *plugin_name(uint32_t i) { return plugin_names[i]; }
FxResult fx_z63_catalog_collect_pkg(FxModuleInventory *out, FxZ63BootPkgHolder **holder) {
    fx_card_boot_wait_ms(0, atomic_load(&collect_delay_ms));
    if (!card_usable() || fx_card_port_boot_aborted()) return FX_IO;
    out->count = atomic_load(&plugin_count);
    out->entries = inventory_entries;
    for (uint32_t i = 0u; i < out->count; ++i) {
        FxDiscoveredModule *e = &inventory_entries[i];
        memset(e, 0, sizeof(*e));
        snprintf(e->id, sizeof(e->id), "%s", plugin_name(i));
        snprintf(e->file, sizeof(e->file), "%s.wlm", plugin_name(i));
        e->enabled = 1u; e->entry_abi = FX_MODULE_ENTRY_SERVICES;
        e->budget_ms = 10u; e->period_ms = 20u;
        e->bytes = 1000u + (i % 5u) * 8u; /* several plugins share one size */
        e->image_bytes = 4096u;
        memset(e->digest, (int)i, sizeof(e->digest));
    }
    if (atomic_load(&with_package)) {
        *holder = fx_card_boot_allocate(0, (uint32_t)sizeof(**holder));
        memset(*holder, 0, sizeof(**holder));
        atomic_store(&(*holder)->refs, 1u);
        atomic_fetch_add(&holders_live, 1u);
        FxZ63BootPkgMeta meta = {.valid = 1u, .dir_phase = 0u};
        memset(meta.digest, (int)atomic_load(&card_digest), sizeof(meta.digest));
        fx_z63_boot_pkg_note_meta(&meta);
    }
    return FX_OK;
}
#pragma clang section bss = "port_bss"
static FxZ63BootPkgMeta port_meta;
#pragma clang section bss = ""
void fx_z63_boot_pkg_note_meta(const FxZ63BootPkgMeta *meta) { port_meta = *meta; }
void fx_z63_boot_pkg_get_meta(FxZ63BootPkgMeta *out) { *out = port_meta; }
void fx_z63_boot_pkg_retain(FxZ63BootPkgHolder *h) { atomic_fetch_add(&h->refs, 1u); }
void fx_z63_boot_pkg_release(FxZ63BootPkgHolder *h) {
    const uint32_t before = atomic_fetch_sub(&h->refs, 1u);
    CHECK(before && before < 100u);
    if (before == 1u) { atomic_fetch_sub(&holders_live, 1u); fx_card_boot_release(0, h); }
}
const FxBootPackageEntry *fx_boot_package_find(const FxBootPackage *p, const char *name) {
    (void)p;
    for (uint32_t i = 0u; i < PLUGINS; ++i) if (!strcmp(name, plugin_name(i))) return &package_entries[i];
    return 0;
}
const uint8_t *fx_boot_package_data(const FxBootPackage *p, const FxBootPackageEntry *e, uint32_t *bytes) {
    (void)p;
    const uint32_t i = (uint32_t)(e - package_entries);
    *bytes = 1000u + (i % 5u) * 8u;
    return package_bytes[i];
}
uint32_t fx_z63_boot_pkg_status(void) { return FX_Z63_BPKG_OK; }
void fx_z63_card_io_stats(FxZ63CardIoStats *out) { memset(out, 0, sizeof(*out)); }
uint32_t fx_z63_timing_get(uint32_t slot) { (void)slot; return 0u; }
int fx_z63_catalog_needs_dir_verify(void) { return 1; }
FxResult fx_z63_catalog_verify_deferred(FxZ63BootPkgHolder *h, FxModuleInventory *out, int *matched) {
    /* The directory check costs about a second: the menu must already be up. */
    FxZ63PortState *port = fx_z63_port_state();
    CHECK(port && atomic_load(&port->menu));
    (void)h; (void)out;
    *matched = 1;
    return FX_OK;
}
int fx_z63_catalog_known(void) { return 1; }
int fx_z63_catalog_uses_fallback(void) { return 0; }
void fx_modules_destroy(FxModuleInventory *v) { memset(v, 0, sizeof(*v)); }

/* ---- plugin sessions ---------------------------------------------------- */
struct FxZ63ModuleSession { uint32_t magic, plugin, open; FxServiceExchange exchange; FxServiceModule api; };
static _Atomic uint32_t running[PLUGINS], starts[PLUGINS], stuck_plugin = UINT32_MAX, stuck_ms, crash_plugin = UINT32_MAX;
static _Atomic uint32_t scope_was_dirty;
enum { MODEL_STACK = 32768u };
FxResult fx_z63_session_layout_stacks(uint32_t package, uint32_t image, FxModuleStacks stacks, FxExecLayout *out) {
    memset(out, 0, sizeof(*out));
    out->bytes = MODEL_STACK + 4096u + ((package + image + stacks.user_bytes + 4095u) & ~4095u);
    return FX_OK;
}
FxResult fx_z63_session_init_stacks(void *allocation, uint32_t bytes, uint32_t package, uint32_t image,
                                    FxModuleStacks stacks, FxZ63ModuleSession **out, FxZ63SessionBuffers *buffers) {
    (void)package; (void)stacks;
    uint8_t *base = (uint8_t *)(((uintptr_t)allocation + 4095u) & ~(uintptr_t)4095u);
    uint8_t *stack = base + 4096u;
    for (uint8_t *p = allocation; p < (uint8_t *)allocation + bytes; ++p)
        if (*p && !(p >= stack && p < stack + MODEL_STACK)) { atomic_store(&scope_was_dirty, 1u); return FX_BUSY; }
    FxZ63ModuleSession *s = (FxZ63ModuleSession *)(void *)base;
    s->magic = 0x465a3953u;
    *buffers = (FxZ63SessionBuffers){.api = &s->api, .exchange = &s->exchange, .kernel_stack = stack,
        .exchange_bytes = sizeof(s->exchange), .stack_bytes = MODEL_STACK,
        .image = stack + MODEL_STACK, .image_bytes = image};
    *out = s;
    return FX_OK;
}
FxResult fx_z63_session_load_memory(FxZ63ModuleSession *s, const uint8_t *data, uint32_t bytes,
                                    const uint8_t digest[32], uint64_t caps) {
    (void)bytes; (void)digest; (void)caps;
    fx_card_boot_wait_ms(0, 30u);
    s->plugin = (uint32_t)((data - package_bytes[0]) / 4096);
    CHECK(s->plugin < PLUGINS);
    if (atomic_fetch_add(&running[s->plugin], 1u)) die(__FILE__, __LINE__, "plugin %u started twice", s->plugin);
    atomic_fetch_add(&starts[s->plugin], 1u);
    s->open = 1u;
    return FX_OK;
}
FxResult fx_z63_session_load(FxZ63ModuleSession *s, const char *native, const char *logical, uint32_t bytes,
                             const uint8_t digest[32], uint64_t caps) {
    (void)logical;
    for (uint32_t i = 0u; i < PLUGINS; ++i)
        if (strstr(native, plugin_name(i))) return fx_z63_session_load_memory(s, package_bytes[i], bytes, digest, caps);
    return FX_IO;
}
FxResult fx_z63_session_retry_load(FxZ63ModuleSession *s) { (void)s; return FX_STATE; }
FxResult fx_z63_session_invoke(FxZ63ModuleSession *s, uint32_t budget, int *result) {
    (void)budget;
    *result = 0;
    ++s->exchange.request.sequence;
    if (s->plugin == atomic_load(&stuck_plugin)) fx_card_boot_wait_ms(0, atomic_load(&stuck_ms));
    return s->plugin == atomic_load(&crash_plugin) ? FX_INTEGRITY : FX_OK;
}
FxResult fx_z63_session_close(FxZ63ModuleSession *s) {
    if (s->open) { s->open = 0u; atomic_fetch_sub(&running[s->plugin], 1u); }
    return FX_OK;
}
int fx_z63_session_pending(const FxZ63ModuleSession *s) { (void)s; return 0; }
const uint8_t *fx_z63_session_package_digest(const FxZ63ModuleSession *s) { (void)s; return 0; }
void fx_z63_session_stack_water(const FxZ63ModuleSession *s, uint32_t *a, uint32_t *b) { (void)s; *a = *b = 0u; }

FxResult fx_platform_init(FxPlatformOwner *o, const FxPlatform *p, uint32_t owner, uint32_t generation, uint32_t caps) {
    (void)o; (void)p; (void)owner; (void)generation; (void)caps; return FX_OK;
}
FxResult fx_platform_bind_module(FxPlatformOwner *o, const FxModule *m, void *image, uint32_t bytes) {
    (void)o; (void)m; (void)image; (void)bytes; return FX_OK;
}
FxResult fx_platform_dispatch(FxPlatformOwner *o, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)q; (void)a; return FX_OK; }
FxResult fx_platform_stop(FxPlatformOwner *o, uint32_t panic) { (void)o; (void)panic; return FX_OK; }
void fx_service_init(FxServiceOwner *s, uint32_t owner, uint32_t generation, uint32_t caps, FxServiceBackend b) {
    memset(s, 0, sizeof(*s)); s->owner = owner; s->generation = generation; s->capabilities = caps; s->backend = b;
}
int fx_service_name(const char *n, uint32_t bytes, int file) { (void)bytes; (void)file; return n[0] != 0; }
FxResult fx_service_event(FxServiceOwner *s, uint32_t e, uint32_t v) { (void)s; (void)e; (void)v; return FX_OK; }
FxResult fx_service_dispatch(FxServiceOwner *s, const FxServiceRequest *q, FxServiceReply *a) {
    s->last_sequence = q->sequence; memset(a, 0, sizeof(*a)); a->sequence = q->sequence; a->result = FX_EMPTY; return FX_OK;
}
void fx_service_fault(FxServiceOwner *s) { s->fault = 1u; }
FxResult fx_service_stop(FxServiceOwner *s) { (void)s; return FX_OK; }
const FxPlatform *fx_z63_sdk_platform(void) { return 0; }

/* ---- settings, menu, diagnostics ---------------------------------------- */
static _Atomic uint32_t card_setting = 0x5a5au; /* what the user saved on the card */
static _Atomic uint32_t bootstrap_events;
#pragma clang section bss = "port_bss"
static uint32_t port_setting;
static uint8_t *menu_block;
#pragma clang section bss = ""
void fx_z63_debug_prepare(FxZ63PortState *s) {
    atomic_store(&s->fenestra_master_on, 1u);
    port_setting = atomic_load(&card_setting);
}
void fx_z63_menu_reserve(FxZ63PortState *s) {
    (void)s;
    if (!menu_block) menu_block = fx_card_boot_allocate(0, 30000u);
}
void fx_z63_menu_install(FxZ63PortState *s) {
    if (atomic_load(&s->menu)) return;
    uint64_t stock = STOCK_ROOT;
    memset(menu_block, 0x11, 30000u);
    CHECK(atomic_compare_exchange_strong(&MENU_ROOT, &stock, (uint64_t)(uintptr_t)menu_block));
    atomic_store(&s->menu, (uintptr_t)menu_block);
}
FxResult fx_z63_menu_uninstall(FxZ63PortState *s) {
    uint64_t ours = atomic_load(&s->menu);
    if (ours) (void)atomic_compare_exchange_strong(&MENU_ROOT, &ours, STOCK_ROOT);
    return FX_OK;
}
int fx_z63_stock_menu_ready(void) { return 1; }
int fx_z63_data_service_guard_active(void) { return 1; }
uint64_t fx_z63_bootstrap_dispatch(void *m, uint32_t sync) { (void)m; (void)sync; atomic_fetch_add(&bootstrap_events, 1u); return 0u; }
FxResult fx_card_port_preimage_check(void) { return FX_OK; }

/* Port variables: reset with the image. The first one also makes sure there is
 * initialised data to restore. */
#pragma clang section bss = "port_bss" data = "port_data"
_Atomic uint32_t fx_card_port_phase;
static _Atomic uint32_t model_data = 0x600df00du;
#pragma clang section bss = "" data = ""

/* Features that take no part in the power cycle. */
FxResult fx_z63_catalog_collect(FxModuleInventory *v) { FxZ63BootPkgHolder *h = 0; return fx_z63_catalog_collect_pkg(v, &h); }
void fx_z63_timing_set(uint32_t slot, uint32_t ms) { (void)slot; (void)ms; }
void fx_z63_timing_begin(void) {}
void fx_z63_timing_end(uint32_t slot) { (void)slot; }
FxResult fx_z63_timing_write(const uint32_t *ms, uint32_t count) { (void)ms; (void)count; return FX_OK; }
void fx_z63_bootdiag_enable(void) {}
void fx_z63_bootdiag_set_app_ready(uint32_t a, uint32_t b, uint32_t c, uint32_t d) { (void)a; (void)b; (void)c; (void)d; }
FxResult fx_z63_bootdiag_write(const char *stage) { (void)stage; return FX_OK; }
void fx_z63_debug_log(FxZ63DebugState *s, uint32_t level, uint32_t ms, const char *text) {
    (void)s; (void)level; (void)ms; (void)text;
}
void fx_z63_debug_shutdown(FxZ63PortState *s) { (void)s; }
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *s, uint32_t id) { (void)s; (void)id; return 0; }
int fx_z63_fenestra_gate_persist_pending(FxZ63PortState *s) { (void)s; return 0; }
int fx_z63_fenestra_gate_r3d_retry(FxZ63PortState *s) { (void)s; return 0; }
int fx_z63_fenestra_gate_set_feature(FxZ63PortState *s, uint32_t id, int on) { (void)s; (void)id; (void)on; return 1; }
void fx_z63_font_boot_if_attached(FxZ63PortState *s) { (void)s; }
void fx_z63_gyro_finish(FxZ63PortState *s) { (void)s; }
void fx_z63_gyro_init(FxZ63PortState *s) { (void)s; }
void fx_z63_gyro_mark_app_ready(FxZ63PortState *s) { (void)s; }
int fx_z63_gyro_route_set(FxZ63PortState *s, int on) { (void)s; (void)on; return 1; }
void fx_z63_gyro_set_enabled(FxZ63PortState *s, int on) { (void)s; (void)on; }
void fx_z63_movie_trace_tick(struct FxZ63PortState *s) { (void)s; }
void fx_z63_nraw_init(FxZ63Nraw *v) { (void)v; race(AT_ATTACH); }
void fx_z63_photo_tools_init(FxZ63PhotoTools *v) { (void)v; }
void fx_z63_pixel_shift_service_init(FxZ63PixelShiftService *v) { (void)v; }
void fx_z63_ptp_init(FxPtp *v) { (void)v; }
void fx_z63_ptp_probe(FxZ63PortState *s) { (void)s; }
int fx_z63_r3d_ne_state(void) { return 0; }
void fx_z63_record_session_init(FxZ63RecordSession *v) { (void)v; }

/* ---- routes ------------------------------------------------------------- */
typedef struct { uint64_t gate; uint32_t site, before, link, reserved; } Route;
__attribute__((aligned(16))) static void gate_b(void) {}
extern const Route fx_card_port_routes[3];
const Route fx_card_port_routes[3] = {
    {(uint64_t)(uintptr_t)gate_b, (uint32_t)SITE_DISPATCH, 0xd503233fu, 0u, 0u},
    {(uint64_t)(uintptr_t)gate_b, (uint32_t)SITE_A, 0xa9bf7bfdu, 1u, 1u},
    {(uint64_t)(uintptr_t)gate_b, (uint32_t)SITE_B, 0x910003fdu, 0u, 2u},
};

/* ---- camera ------------------------------------------------------------- */
extern FxResult fx_card_port_install(const FxCardPayloadBoot *);
extern FxResult fx_card_port_attach(void);
extern uint64_t fx_z63_card_port_dispatch(void *, uint32_t);
static uint8_t *stock_image;
static FxResult arena_copy(uint32_t offset, const void *data, uint32_t bytes) {
    race(AT_INSTALL);
    memcpy((void *)(uintptr_t)(ARENA + offset), data, bytes);
    return FX_OK;
}
static uint32_t word_at(uint64_t va) { return *(const volatile uint32_t *)(uintptr_t)va; }

/* Sysc: the Loader's hook always runs first, the Port only while patched in. */
static void post(uint32_t event) {
    uint32_t message[16] = {0};
    message[8] = event;
    if (event == 8u) {
        if (atomic_load(&CTRL32(0))) {
            atomic_fetch_or(&CTRL32(4), 4u);
            uint32_t started = 1u;
            (void)atomic_compare_exchange_strong(&CTRL32(0), &started, 2u);
        }
    } else if (event == 25u) atomic_store(&CTRL32(48), 1u);
    if (word_at(SITE_DISPATCH) != fx_card_port_routes[0].before)
        (void)fx_z63_card_port_dispatch(message, 0u);
}
static void request_off(void) { atomic_store(&SYS32(0x18), 1u); }
static void begin_off(void) {
    atomic_store(&SYS32(0), 2u);
    atomic_store(&SYS32(0x18), 0u);
    post(8u);
}
static void power_off(void) { request_off(); fx_card_boot_wait_ms(0, 10u); begin_off(); }
static void *race_main(void *unused) { (void)unused; power_off(); return 0; }
static pthread_t racer;
static void race(uint32_t point) {
    if (atomic_load(&race_at) != point) return;
    atomic_store(&race_at, 0u);
    if (atomic_load(&race_request_only)) { atomic_store(&race_hit, 1u); request_off(); return; }
    CHECK(!pthread_create(&racer, 0, race_main, 0));
    atomic_store(&race_hit, 1u); /* racer is valid from here on */
    fx_card_boot_wait_ms(0, 40u);
}
/* What the stock machine does after the user switches back on. */
static void begin_cancel(uint32_t after_ms) {
    fx_card_boot_wait_ms(0, after_ms / 2u);
    atomic_store(&SYS32(0x90), 3u);          /* card unmounted by the power-off */
    atomic_store(&SYS8(0x0e), 1u);           /* shutdown steps done */
    atomic_store(&SYS8(0x0d), 1u);
    fx_card_boot_wait_ms(0, after_ms / 2u);
    atomic_store(&SYS32(0), 3u);
}
static void end_cancel(uint32_t card) {
    atomic_store(&SYS32(0x90), card);
    atomic_store(&SYS8(0x15), 1u);
    atomic_store(&SYS32(0), 1u);
    fx_card_boot_wait_ms(0, 60u);
    atomic_store(&SYS8(0x0d), 0u);
    atomic_store(&SYS8(0x0e), 0u);
    atomic_store(&SYS8(0x15), 0u);
}
static void cancel(uint32_t after_ms) {
    begin_cancel(after_ms);
    fx_card_boot_wait_ms(0, 400u);
    end_cancel(2u);
}

static pthread_t loader;
static void *loader_main(void *unused) {
    (void)unused;
    FxCardPayloadBoot boot = {.abi = 1u, .bytes = sizeof(boot), .capacity = 0x5d000u, .copy = arena_copy,
        .loader_abi = 3u, .loader_flags = 0x7fu, .arena_address = ARENA, .alias_address = ALIAS_BASE};
    if (fx_card_port_install(&boot) == FX_OK) {
        uint32_t started = 1u;
        if (atomic_compare_exchange_strong(&CTRL32(0), &started, 3u)) {
            (void)fx_card_port_attach();
            if (atomic_load(&CTRL32(0)) == 3u) atomic_store(&CTRL32(0), 4u);
        }
    }
    memset(&boot, 0xee, sizeof(boot)); /* the Loader's stack is gone afterwards */
    return 0;
}
static void start_loader(void) {
    CTRL32(16) = FX_BOOT_DRIVE_MAGIC | 'A';
    CTRL32(28) = 3u;
    CTRL32(32) = 0x7fu;
    *(volatile uint64_t *)(uintptr_t)(FX_BOOT_CONTROL_ADDRESS + 40u) = ALIAS_BASE;
    CTRL32(48) = 1u;
    atomic_store(&CTRL32(4), FX_BOOT_GATE_START_OPEN);
    atomic_store(&CTRL32(0), 1u);
    CHECK(!pthread_create(&loader, 0, loader_main, 0));
}
static void setup(void) {
    setvbuf(stdout, 0, _IONBF, 0);
    clock_start = real_us();
    ram = memfd_create("stock", 0);
    CHECK(ram >= 0 && !ftruncate(ram, (off_t)(CODE_BYTES + HEAP_BYTES)));
    CHECK(mmap((void *)(uintptr_t)CODE_BASE, CODE_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED_NOREPLACE,
               ram, 0) == (void *)(uintptr_t)CODE_BASE);
    CHECK(mmap((void *)(uintptr_t)HEAP_BASE, HEAP_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED_NOREPLACE,
               ram, (off_t)CODE_BYTES) == (void *)(uintptr_t)HEAP_BASE);
    CHECK(mmap((void *)(uintptr_t)ALIAS_BASE, 1024u * PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
               -1, 0) == (void *)(uintptr_t)ALIAS_BASE);
    CHECK(mmap((void *)(uintptr_t)SYSTEM_PAGE, PAGE, PROT_READ | PROT_WRITE,
               MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == (void *)(uintptr_t)SYSTEM_PAGE);
    for (uint32_t i = 0u; i < CODE_BYTES / PAGE; ++i) code_offset[i] = (uint64_t)i * PAGE;
    map_page(ALIAS_BASE, FX_BOOT_CONTROL_ADDRESS - CODE_BASE);
    alias_mapped[0] = 1u;
    for (uint64_t a = CODE_BASE; a < CODE_BASE + CODE_BYTES; a += 4u)
        *(uint32_t *)(uintptr_t)a = (uint32_t)(a * 2654435761u);
    memset((void *)(uintptr_t)FX_BOOT_CONTROL_ADDRESS, 0, PAGE);
    for (uint32_t i = 0u; i < 3u; ++i) *(uint32_t *)(uintptr_t)fx_card_port_routes[i].site = fx_card_port_routes[i].before;
    for (uint32_t i = 0u; i < PLUGINS; ++i)
        snprintf(plugin_names[i], sizeof(plugin_names[i]), i ? "plug%02u" : "rawprec", i);
    MENU_ROOT = STOCK_ROOT;
    atomic_store(&SYS32(0), 1u);
    atomic_store(&SYS32(0x90), 2u);
    stock_image = malloc(CODE_BYTES);
    memcpy(stock_image, (void *)(uintptr_t)CODE_BASE, CODE_BYTES);
}

static uint32_t plugins_running(void) {
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < PLUGINS; ++i) n += atomic_load(&running[i]);
    return n;
}
static uint32_t resumes(void) { FxHotInfo i; fx_hot_resume_info(&i); return i.count; }
static uint32_t reason(void) { FxHotInfo i; fx_hot_resume_info(&i); return i.reason; }
#define WAIT_FOR(x, ms) do { const uint64_t end_ = fx_card_boot_clock_ms(0) + (ms); \
    while (!(x)) { if (fx_card_boot_clock_ms(0) > end_) die(__FILE__, __LINE__, \
        "timeout: %s (reason %u, resumes %u, plugins %u)", #x, reason(), resumes(), plugins_running()); \
        usleep(200); } } while (0)

/* Everything the Port put into stock memory is there. */
static int up(void) {
    FxZ63PortState *s = fx_z63_port_state();
    return s && atomic_load(&s->menu) && atomic_load(&MENU_ROOT) == atomic_load(&s->menu) &&
        plugins_running() == atomic_load(&plugin_count) && atomic_load(&CTRL32(0)) == 4u &&
        word_at(SITE_A) != fx_card_port_routes[1].before && atomic_load(&s->app_ready);
}
static void check_up(void) {
    WAIT_FOR(up(), 9000u);
    EQUAL(atomic_load(&model_data), 0x600df00du);
    FxZ63PortState *s = fx_z63_port_state();
    EQUAL(port_setting, atomic_load(&card_setting));
    EQUAL(atomic_load(&s->worker_count), atomic_load(&plugin_count));
    for (uint32_t i = 0u; i < 3u; ++i) CHECK(word_at(fx_card_port_routes[i].site) != fx_card_port_routes[i].before);
}
/* Not one byte of stock memory differs from before the first install: that
 * covers code pages, routes and roots. The veneer arena belongs to the Loader. */
static void check_stock(void) {
    const uint64_t control = FX_BOOT_CONTROL_ADDRESS - CODE_BASE, arena = ARENA - CODE_BASE;
    const uint8_t *now = (const uint8_t *)(uintptr_t)CODE_BASE;
    for (uint64_t p = 0u; p < CODE_BYTES; p += PAGE) {
        EQUAL(code_offset[p / PAGE], p);
        if (p != control && (p < arena || p >= arena + 0x5d000u) && memcmp(now + p, stock_image + p, PAGE))
            die(__FILE__, __LINE__, "stock page +%llx differs", (unsigned long long)p);
    }
    for (uint32_t i = 0u; i < 192u; ++i)
        if (CONTROL[i]) die(__FILE__, __LINE__, "control page +%u is %u", i, CONTROL[i]);
    EQUAL(plugins_running(), 0u);
    EQUAL(atomic_load(&holders_live), 0u);
    for (uint32_t i = 1u; i < 1024u; ++i) EQUAL(alias_mapped[i], 0u);
}
static void stay_stock(uint32_t ms) {
    const uint64_t end = fx_card_boot_clock_ms(0) + ms;
    const uint32_t before = resumes();
    while (fx_card_boot_clock_ms(0) < end) {
        CHECK(word_at(SITE_A) == fx_card_port_routes[1].before && !atomic_load(&CTRL32(4)));
        usleep(500);
    }
    EQUAL(resumes(), before);
    check_stock();
}
static uint32_t recorded_reason(void) {
    return ((FxBootPcRecord *)(uintptr_t)(FX_BOOT_CONTROL_ADDRESS + FX_BOOT_PC_RECORD_OFFSET))->sd_flags >> 24;
}
static void gave_up(uint32_t why, uint32_t ms) {
    WAIT_FOR(reason() == why, ms);
    fx_card_boot_wait_ms(0, 50u);
    EQUAL(recorded_reason(), why);
    stay_stock(1500u);
}
static void cold_boot(void) { setup(); start_loader(); check_up(); pthread_join(loader, 0); }

/* ---- scenarios ---------------------------------------------------------- */
static void a_once(void) {
    cold_boot();
    const uint32_t tasks_before = atomic_load(&task_count);
    CHECK(!strstr(bootrec, "hot_resume="));
    atomic_store(&model_data, 1u);
    power_off();
    check_stock();
    cancel(1200u);
    WAIT_FOR(resumes() == 1u, 9000u);
    check_up();
    check_stacks();
    EQUAL(reason(), FX_HOT_DONE);
    EQUAL(atomic_load(&task_count), tasks_before);
    EQUAL(atomic_load(&card_open_while_away), 0u);
    EQUAL(atomic_load(&card_writes), 0u); /* nothing before the quiet period */
    WAIT_FOR(atomic_load(&bootrec_writes) == 1u, 15000u);
    fx_card_boot_wait_ms(0, 1000u);
    EQUAL(atomic_load(&bootrec_writes), 1u);
    char *line = strstr(bootrec, "hot_resume=");
    unsigned count = 0, ms = 0, plugins = 0, why = 0;
    CHECK(line && sscanf(line, "hot_resume=%u:%u:%u:%u", &count, &ms, &plugins, &why) == 4);
    EQUAL(count, 1u); EQUAL(plugins, PLUGINS); EQUAL(why, 1u);
    CHECK(ms && ms < 9000u);
    printf("resume_ms=%u\n", ms);
}
static void a_five(void) {
    cold_boot();
    const uint32_t tasks_before = atomic_load(&task_count);
    WAIT_FOR(!atomic_load(&holders_live), 3000u);
    uint64_t live[6] = {heap_live};
    atomic_store(&card_setting, 0x1234u); /* changed and saved by the user */
    for (uint32_t i = 1u; i <= 5u; ++i) {
        power_off();
        check_stock();
        cancel(i & 1u ? 300u : 4500u);
        WAIT_FOR(resumes() == i, 12000u);
        check_up();
        WAIT_FOR(!atomic_load(&holders_live), 3000u);
        live[i] = heap_live;
        if (getenv("HOT_HEAP"))
            for (uint32_t b = 0u; b < heap_blocks; ++b)
                if (heap[b].live) fprintf(stderr, "cycle %u block %u bytes %u\n", i, b, heap[b].bytes);
    }
    for (uint32_t p = 0u; p < PLUGINS; ++p) EQUAL(atomic_load(&starts[p]), 6u);
    EQUAL(atomic_load(&task_count), tasks_before);
    check_stacks();
    printf("heap:");
    for (uint32_t i = 0u; i < 6u; ++i) printf(" %llu", (unsigned long long)live[i]);
    printf("\n");
    for (uint32_t i = 3u; i <= 5u; ++i) EQUAL(live[i], live[2]);
    power_off();
    check_stock();
}
static void b_completed(void) {
    cold_boot();
    power_off();
    check_stock();
    const uint32_t opens = atomic_load(&card_opens);
    begin_cancel(2000u);
    atomic_store(&SYS32(0), 2u);          /* no cancel: it stays in shutdown */
    stay_stock(3000u);
    atomic_fetch_add(&clock_jump, 60000u); /* RAM kept, CPU stopped, new start */
    atomic_store(&SYS32(0), 1u);
    atomic_store(&SYS32(0x90), 2u);
    gave_up(FX_HOT_CLOCK, 3000u);
    EQUAL(atomic_load(&card_opens), opens);
}
/* Power off again at `ms` into the reinstall, then let the cancel complete. */
static _Atomic uint32_t c_at;
static void *c_thread(void *unused) {
    (void)unused;
    WAIT_FOR(fx_hot_resume_busy() || resumes(), 9000u);
    fx_card_boot_wait_ms(0, atomic_load(&c_at));
    power_off();
    return 0;
}
static void c_again(uint32_t at) {
    cold_boot();
    const uint32_t tasks_before = atomic_load(&task_count);
    atomic_store(&collect_delay_ms, 150u);
    atomic_store(&c_at, at);
    pthread_t t;
    CHECK(!pthread_create(&t, 0, c_thread, 0));
    power_off();
    cancel(800u);
    pthread_join(t, 0);
    WAIT_FOR(!fx_hot_resume_busy() && !plugins_running() && !atomic_load(&CTRL32(4)), 6000u);
    fx_card_boot_wait_ms(0, 300u);
    check_stock();
    stay_stock(500u);
    const uint32_t before = resumes();
    cancel(1000u);
    WAIT_FOR(resumes() == before + 1u, 9000u);
    check_up();
    check_stacks();
    EQUAL(atomic_load(&task_count), tasks_before);
}
static void c_point(uint32_t point, uint32_t request_only) {
    cold_boot();
    atomic_store(&race_request_only, request_only);
    atomic_store(&race_at, point);
    power_off();
    cancel(800u);
    WAIT_FOR(atomic_load(&race_hit), 5000u);
    if (request_only) {
        /* Seen before anything calls ev 8: the reinstall withdraws by itself. */
        fx_card_boot_wait_ms(0, 500u);
        EQUAL(resumes(), 0u);
        check_stock();
        begin_off();
    } else pthread_join(racer, 0);
    fx_card_boot_wait_ms(0, 500u);
    EQUAL(resumes(), 0u);
    check_stock();
    /* Seen before the attach: no plugin was started for a cycle already over. */
    if (point != AT_ATTACH) for (uint32_t p = 0u; p < PLUGINS; ++p) EQUAL(atomic_load(&starts[p]), 1u);
    cancel(800u);
    WAIT_FOR(resumes() == 1u, 9000u);
    check_up();
}
/* The request is up but ev 8 has not been posted when the last check runs. */
static void c_request(void) {
    cold_boot();
    power_off();
    begin_cancel(500u);
    end_cancel(2u);
    request_off();
    stay_stock(800u);
    begin_off();
    stay_stock(500u);
    cancel(500u);
    WAIT_FOR(resumes() == 1u, 9000u);
    check_up();
}
/* Queued behind a cancel: taken as soon as the machine is running again. */
static void c_queued(void) {
    cold_boot();
    power_off();
    begin_cancel(500u);
    atomic_store(&SYS32(0x34), 1u);
    end_cancel(2u);
    stay_stock(800u);
    atomic_store(&SYS32(0x34), 0u);
    power_off();
    cancel(500u);
    WAIT_FOR(resumes() == 1u, 9000u);
    check_up();
}
static void d_early(uint32_t at) {
    setup();
    atomic_store(&collect_delay_ms, 300u);
    start_loader();
    WAIT_FOR(atomic_load(&CTRL32(0)) >= 3u, 3000u);
    WAIT_FOR(atomic_load(&task_count), 3000u);
    fx_card_boot_wait_ms(0, at);
    power_off();
    pthread_join(loader, 0);
    if (atomic_load(&CTRL32(4))) { /* undo refused: attach overran its window */
        cancel(800u);
        WAIT_FOR(reason() == FX_HOT_UNDO_DIRTY, 3000u);
        printf("not resumed\n");
        return;
    }
    check_stock();
    cancel(800u);
    WAIT_FOR(resumes() == 1u, 9000u);
    check_up();
    for (uint32_t p = 0u; p < PLUGINS; ++p) CHECK(atomic_load(&starts[p]) <= 2u);
}
static void d_before_commit(void) {
    setup();
    request_off();
    atomic_store(&CTRL32(0), 1u);
    begin_off();
    start_loader();
    atomic_store(&CTRL32(4), FX_BOOT_GATE_START_OPEN | 4u);
    pthread_join(loader, 0);
    cancel(800u);
    fx_card_boot_wait_ms(0, 3000u);
    EQUAL(resumes(), 0u);
    CHECK(word_at(SITE_A) == fx_card_port_routes[1].before);
}
static void e_stuck(void) {
    cold_boot();
    atomic_store(&stuck_ms, 2500u);
    atomic_store(&stuck_plugin, 5u);
    fx_card_boot_wait_ms(0, 300u);
    power_off();
    /* The ev-8 path ran out of time: the code pages stay, aborted... */
    CHECK(atomic_load(&CTRL32(4)) & 4u);
    atomic_store(&stuck_plugin, UINT32_MAX);
    /* ...until the last plugin has ended and the watcher gives them back. */
    WAIT_FOR(!atomic_load(&CTRL32(4)), 5000u);
    check_stock();
    cancel(800u);
    WAIT_FOR(resumes() == 1u, 9000u);
    check_up();
}
/* The cancel is over before the stuck plugin ends. */
static void e_stuck_long(void) {
    cold_boot();
    atomic_store(&stuck_ms, 6000u);
    atomic_store(&stuck_plugin, 5u);
    fx_card_boot_wait_ms(0, 300u);
    power_off();
    atomic_store(&stuck_plugin, UINT32_MAX);
    cancel(500u);
    WAIT_FOR(resumes() == 1u, 15000u);
    check_up();
}
/* A plugin that faulted on its own is parked too and gets a fresh start. */
static void e_faulted(void) {
    cold_boot();
    atomic_store(&crash_plugin, 4u);
    WAIT_FOR(plugins_running() == PLUGINS - 1u, 3000u);
    atomic_store(&crash_plugin, UINT32_MAX);
    power_off();
    check_stock();
    cancel(800u);
    WAIT_FOR(resumes() == 1u, 9000u);
    check_up();
}
static void f_removed(void) {
    cold_boot();
    power_off();
    const uint32_t opens = atomic_load(&card_opens);
    begin_cancel(800u);
    end_cancel(0u);
    gave_up(FX_HOT_NO_CARD, 70000u);
    EQUAL(atomic_load(&card_opens), opens);
}
static void f_swapped(void) {
    cold_boot();
    power_off();
    begin_cancel(800u);
    atomic_store(&SYS32(0x90), 0u);
    fx_card_boot_wait_ms(0, 300u);
    atomic_store(&card_digest, 9u);
    end_cancel(2u);
    gave_up(FX_HOT_OTHER_CARD, 3000u);
    for (uint32_t p = 0u; p < PLUGINS; ++p) EQUAL(atomic_load(&starts[p]), 1u);
}
static void f_swapped_no_package(void) {
    setup();
    atomic_store(&with_package, 0u);
    start_loader();
    check_up();
    power_off();
    begin_cancel(800u);
    atomic_store(&SYS32(0x90), 0u);
    fx_card_boot_wait_ms(0, 300u);
    end_cancel(2u);
    gave_up(FX_HOT_OTHER_CARD, 3000u);
}
static void f_no_package(void) {
    setup();
    atomic_store(&with_package, 0u);
    start_loader();
    check_up();
    power_off();
    cancel(800u);
    WAIT_FOR(resumes() == 1u, 9000u);
    check_up();
}
static void g_stuck_two(void) {
    cold_boot();
    power_off();
    gave_up(FX_HOT_TIMEOUT, 70000u);
    atomic_store(&SYS32(0), 1u); /* too late: nobody is watching any more */
    stay_stock(1000u);
}
static void g_bad_state(void) {
    cold_boot();
    power_off();
    atomic_store(&SYS32(0), 0xdeadu);
    gave_up(FX_HOT_BAD_STATE, 2000u);
}
static void g_unreadable(void) {
    cold_boot();
    power_off();
    atomic_store(&system_unreadable, 1u);
    gave_up(FX_HOT_BAD_STATE, 2000u);
}
static void g_restore_failed(void) {
    cold_boot();
    atomic_store(&fail_page_restore, 1u);
    power_off();
    CHECK(atomic_load(&CTRL32(4)) & 4u);
    cancel(500u);
    WAIT_FOR(reason() == FX_HOT_UNDO_DIRTY, 3000u);
    EQUAL(resumes(), 0u);
}
/* A stock word that is not what the install expects stops the reinstall. */
static void g_foreign(void) {
    cold_boot();
    power_off();
    *(uint32_t *)(uintptr_t)SITE_A ^= 1u;
    cancel(500u);
    WAIT_FOR(reason() == FX_HOT_INSTALL, 9000u);
    *(uint32_t *)(uintptr_t)SITE_A ^= 1u;
    fx_card_boot_wait_ms(0, 50u);
    EQUAL(recorded_reason(), FX_HOT_INSTALL);
    stay_stock(500u);
}

int main(int argc, char **argv) {
    static const struct { const char *name; void (*run)(void); } plain[] = {
        {"a_once", a_once}, {"a_five", a_five}, {"b_completed", b_completed}, {"c_request", c_request},
        {"c_queued", c_queued}, {"d_before_commit", d_before_commit}, {"e_stuck", e_stuck},
        {"e_stuck_long", e_stuck_long},
        {"e_faulted", e_faulted}, {"f_removed", f_removed}, {"f_swapped", f_swapped},
        {"f_swapped_no_package", f_swapped_no_package}, {"f_no_package", f_no_package},
        {"g_stuck_two", g_stuck_two}, {"g_bad_state", g_bad_state}, {"g_unreadable", g_unreadable},
        {"g_restore_failed", g_restore_failed}, {"g_foreign", g_foreign},
    };
    CHECK(argc >= 2);
    if (!strcmp(argv[1], "c_again")) c_again((uint32_t)atoi(argv[2]));
    else if (!strcmp(argv[1], "c_point")) c_point((uint32_t)atoi(argv[2]), (uint32_t)atoi(argv[3]));
    else if (!strcmp(argv[1], "d_early")) d_early((uint32_t)atoi(argv[2]));
    else {
        uint32_t i = 0u;
        while (i < sizeof(plain) / sizeof(plain[0]) && strcmp(argv[1], plain[i].name)) ++i;
        CHECK(i < sizeof(plain) / sizeof(plain[0]));
        plain[i].run();
    }
    printf("ok %s\n", argv[1]);
    fflush(stdout);
    _exit(0);
}
