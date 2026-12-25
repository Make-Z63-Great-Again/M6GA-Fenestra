#include "hot_resume.h"
#include "port.h"
#include "boot_package_cache.h"
#include "storage_paths.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

extern FxResult fx_card_port_install(const FxCardPayloadBoot *);
extern FxResult fx_card_port_attach(void);
extern int fx_card_port_boot_aborted(void);

/* C2.01 system control block: power state word and the request/phase words of
 * the current power cycle, plus the slot-0 card state. All in one page. */
#ifndef FX_HOT_SYSTEM_BASE
#define FX_HOT_SYSTEM_BASE UINT64_C(0xa035cef28)
#endif
enum {
    SYS_STATE = 0x00u, SYS_OFF_REQUEST = 0x18u, SYS_OFF_QUEUED = 0x34u,
    SYS_STEPS_DONE = 0x0eu, SYS_RESUME_DONE = 0x15u, SYS_CARD = 0x90u,
    STATE_RUNNING = 1u, STATE_SHUTTING = 2u, STATE_RESUMING = 3u,
    CARD_EMPTY = 0u, CARD_MOUNTED = 2u,
};

#ifndef FX_HOT_IMAGE_BOUNDS
extern uint8_t __fx_pie_rx_end[], __fx_pie_rw_file_end[];
extern uint8_t __fx_rw_reset_begin[], __fx_pie_mem_end[];
#define DATA_BEGIN __fx_pie_rx_end
#define DATA_END __fx_pie_rw_file_end
#define BSS_BEGIN __fx_rw_reset_begin
#define BSS_END __fx_pie_mem_end
#else
#include FX_HOT_IMAGE_BOUNDS
#endif

enum {
    POLL_MS = 50u, IDLE_POLL_MS = 200u, STABLE_READS = 3u, BAD_READS = 3u,
    FROZEN_MS = 3000u, GIVE_UP_MS = 60000u, THREAD_WAIT_MS = 3000u,
    LOADER_STOP_MS = 6000u, UNDO_WAIT_MS = 2000u, LATE_UNDO_MS = 60000u, LATE_UNDO_TRIES = 3u, DATA_LIMIT = 256u,
};
enum { UNDO_IDLE, UNDO_RUNNING, UNDO_CLEAN, UNDO_DIRTY };

static FX_HOT_KEEP struct {
    FxCardPayloadBoot boot;
    uint8_t data[DATA_LIMIT];
    FxZ63BootPkgMeta package;
    FxHotInfo info;
    uint32_t captured, generation, card_stayed;
    _Atomic uint32_t undo, busy;
    uint32_t loader_abi, loader_version;
    char boot_drive;
} keep;

/* ---- allocation ledger -------------------------------------------------- */

enum { HEAP_SLOTS = 640u, TAG_FREE = 0u, TAG_BUSY = 1u, TAG_LIVE = 2u, TAG_RETIRED = 3u,
       CODE_PAGE_BYTES = 2u * FX_BOOT_PAGE - 1u, STATE_BYTES_MIN = 1u << 20 };
/* tag: low two bits TAG_*, the rest the generation the block last lived in. */
typedef struct { uintptr_t memory; uint32_t bytes; _Atomic uint32_t tag; } HeapSlot;
static FX_HOT_KEEP HeapSlot heap_slots[HEAP_SLOTS];
static FX_HOT_KEEP _Atomic uint32_t heap_used, heap_overflow;

static uint32_t tag_of(uint32_t kind) { return keep.generation << 2 | kind; }

void *fx_hot_heap_reuse(uint32_t bytes) {
    if (!keep.generation) return 0;
    const uint32_t used = atomic_load_explicit(&heap_used, memory_order_acquire);
    for (uint32_t i = 0u; i < used; ++i) {
        HeapSlot *slot = &heap_slots[i];
        uint32_t tag = atomic_load_explicit(&slot->tag, memory_order_acquire);
        if ((tag & 3u) != TAG_RETIRED || slot->bytes != bytes) continue;
        /* A private code-page copy is unreachable once the stock mapping is
         * back, and the Port state (the only block this large) is never handed
         * to stock code. Any other block sits out one session, so a stock reader
         * that still holds a pointer from before the power-off finds it intact. */
        if (bytes != CODE_PAGE_BYTES && bytes < STATE_BYTES_MIN && (tag >> 2) + 2u > keep.generation) continue;
        if (atomic_compare_exchange_strong_explicit(&slot->tag, &tag, tag_of(TAG_LIVE),
                memory_order_acq_rel, memory_order_relaxed))
            return (void *)slot->memory;
    }
    return 0;
}

void fx_hot_heap_note(void *memory, uint32_t bytes) {
    if (!memory) return;
    for (uint32_t i = 0u; i < HEAP_SLOTS; ++i) {
        HeapSlot *slot = &heap_slots[i];
        uint32_t tag = TAG_FREE;
        if (!atomic_compare_exchange_strong_explicit(&slot->tag, &tag, TAG_BUSY,
                memory_order_acq_rel, memory_order_relaxed)) continue;
        slot->memory = (uintptr_t)memory;
        slot->bytes = bytes;
        atomic_store_explicit(&slot->tag, tag_of(TAG_LIVE), memory_order_release);
        uint32_t used = atomic_load_explicit(&heap_used, memory_order_relaxed);
        while (used < i + 1u && !atomic_compare_exchange_weak_explicit(
                   &heap_used, &used, i + 1u, memory_order_acq_rel, memory_order_relaxed)) {}
        return;
    }
    atomic_store_explicit(&heap_overflow, 1u, memory_order_release);
}

void fx_hot_heap_forget(void *memory) {
    const uint32_t used = atomic_load_explicit(&heap_used, memory_order_acquire);
    if (!memory) return;
    for (uint32_t i = 0u; i < used; ++i) {
        HeapSlot *slot = &heap_slots[i];
        const uint32_t tag = atomic_load_explicit(&slot->tag, memory_order_acquire);
        if ((tag & 3u) == TAG_LIVE && slot->memory == (uintptr_t)memory) {
            atomic_store_explicit(&slot->tag, TAG_FREE, memory_order_release);
            return;
        }
    }
}

uint32_t fx_hot_heap_held(void) {
    uint32_t bytes = 0u;
    const uint32_t used = atomic_load_explicit(&heap_used, memory_order_acquire);
    for (uint32_t i = 0u; i < used; ++i)
        if (atomic_load_explicit(&heap_slots[i].tag, memory_order_acquire) & 2u)
            bytes += heap_slots[i].bytes;
    return bytes;
}

static void heap_retire(void) {
    const uint32_t used = atomic_load_explicit(&heap_used, memory_order_acquire);
    for (uint32_t i = 0u; i < used; ++i) {
        uint32_t tag = atomic_load_explicit(&heap_slots[i].tag, memory_order_acquire);
        if ((tag & 3u) == TAG_LIVE)
            atomic_store_explicit(&heap_slots[i].tag, (tag & ~3u) | TAG_RETIRED,
                                  memory_order_release);
    }
    ++keep.generation;
}

/* ---- image snapshot and reset ------------------------------------------- */

void fx_hot_resume_capture(const FxCardPayloadBoot *boot) {
    const uint32_t bytes = (uint32_t)(DATA_END - DATA_BEGIN);
    /* Needed even when the image is not kept: every FENESTRA path uses it. */
    if (!keep.captured && boot && boot->bytes >= FX_CARD_BOOT_V2_MIN_BYTES) {
        keep.loader_abi = boot->loader_abi;
        keep.loader_version = (boot->loader_flags & FX_CARD_BOOT_FLAG_LOADER_VERSION)
            ? boot->reserved : 0u;
    }
    if (!keep.captured && boot && boot->bytes >= FX_CARD_BOOT_V3_MIN_BYTES)
        keep.boot_drive = (char)boot->boot_drive;
    if (keep.captured || !boot || !boot->copy || bytes > DATA_LIMIT ||
        boot->bytes < FX_CARD_BOOT_V2_MIN_BYTES || boot->bytes > sizeof(keep.boot))
        return;
    /* boot lives on the Loader worker's stack. The installer only needs the
     * arena, the alias and copy(), which is Loader code in Flash. */
    memcpy(&keep.boot, boot, boot->bytes);
    keep.boot.io = 0;
    keep.boot.target = 0;
    keep.boot.application = 0;
    memcpy(keep.data, DATA_BEGIN, bytes);
    keep.generation = 1u;
    keep.captured = 1u;
}

/* Older Loaders leave the field 0 and only ever start from A. */
char fx_z63_boot_drive(void) {
    return keep.boot_drive == 'B' ? 'B' : 'A';
}

uint32_t fx_z63_loader_abi(void) {
    return keep.loader_abi;
}

uint32_t fx_z63_loader_version(void) {
    return keep.loader_version;
}

__attribute__((noinline)) static void reset_image(void) {
    heap_retire();
    memcpy(DATA_BEGIN, keep.data, (uint32_t)(DATA_END - DATA_BEGIN));
    memset(BSS_BEGIN, 0, (uint32_t)(BSS_END - BSS_BEGIN));
    atomic_thread_fence(memory_order_seq_cst);
}

/* ---- undo arbitration --------------------------------------------------- */

int fx_hot_resume_busy(void) {
    return atomic_load_explicit(&keep.busy, memory_order_acquire) != 0u;
}

int fx_hot_resume_undo_begin(void) {
    uint32_t state = atomic_load_explicit(&keep.undo, memory_order_acquire);
    while (state == UNDO_IDLE || state == UNDO_DIRTY)
        if (atomic_compare_exchange_weak_explicit(&keep.undo, &state, UNDO_RUNNING,
                memory_order_acq_rel, memory_order_acquire))
            return 1;
    for (uint32_t t = 0u; t < UNDO_WAIT_MS && state == UNDO_RUNNING; t += 5u) {
        if (fx_card_boot_wait_ms(0, 5u) != FX_OK) break;
        state = atomic_load_explicit(&keep.undo, memory_order_acquire);
    }
    return 0;
}

void fx_hot_resume_undo_end(int clean) {
    FxZ63BootPkgMeta meta;
    fx_z63_boot_pkg_get_meta(&meta);
    /* A session cut short before it read the package keeps the older digest. */
    if (meta.valid) keep.package = meta;
    atomic_store_explicit(&keep.undo, clean ? UNDO_CLEAN : UNDO_DIRTY, memory_order_release);
}

int fx_hot_resume_same_card(const uint8_t digest[32], FxZ63BootPkgMeta *meta) {
    if (!fx_hot_resume_busy() || !keep.card_stayed || !keep.package.valid ||
        !keep.package.dir_mod_count || memcmp(digest, keep.package.digest, 32u)) return 0;
    *meta = keep.package;
    return 1;
}

/* ---- watcher ------------------------------------------------------------ */

static int read_status(FxHotStatus *out) {
    const uintptr_t base = (uintptr_t)FX_HOT_SYSTEM_BASE;
    if (fx_card_boot_translation(base & ~(uintptr_t)(FX_BOOT_PAGE - 1u), 0u) & 1u) return 0;
#define WORD(offset) (*(const volatile uint32_t *)(base + (offset)))
#define BYTE(offset) (*(const volatile uint8_t *)(base + (offset)))
    out->state = WORD(SYS_STATE);
    out->off_request = WORD(SYS_OFF_REQUEST);
    out->off_queued = WORD(SYS_OFF_QUEUED);
    out->flags = (uint32_t)BYTE(SYS_STEPS_DONE) | BYTE(SYS_RESUME_DONE);
    out->card = WORD(SYS_CARD);
#undef WORD
#undef BYTE
    return 1;
}

uint32_t fx_hot_poll(FxHotPoll *poll, const FxHotStatus *s, uint64_t now, uint32_t trigger) {
    if (!poll->started) {
        poll->started = 1u;
        poll->began_ms = poll->last_ms = now;
    }
    /* A completed power-off never resumes this thread; a suspended one shows
     * up as a hole in the clock. Either way this is not a cancel. */
    if (now < poll->last_ms || now - poll->last_ms > FROZEN_MS) return FX_HOT_CLOCK;
    poll->last_ms = now;
    if (!s || s->state > STATE_RESUMING) {
        poll->stable = 0u;
        return ++poll->bad >= BAD_READS ? FX_HOT_BAD_STATE : FX_HOT_WAIT;
    }
    poll->bad = 0u;
    if (s->card == CARD_EMPTY) poll->saw_no_card = 1u;
    if (s->state == STATE_SHUTTING || s->state == STATE_RESUMING || s->off_request)
        poll->seen_off = 1u;
    const int quiet = !s->off_request && !s->off_queued;
    const int back = trigger == 13u
        ? s->state == STATE_RESUMING && quiet
        : s->state == STATE_RUNNING && quiet && !s->flags && s->card == CARD_MOUNTED;
    poll->stable = back && poll->seen_off ? poll->stable + 1u : 0u;
    if (poll->stable >= STABLE_READS) return FX_HOT_GO;
    if (now - poll->began_ms >= GIVE_UP_MS)
        return s->state == STATE_RUNNING && s->card != CARD_MOUNTED ? FX_HOT_NO_CARD
                                                                    : FX_HOT_TIMEOUT;
    return FX_HOT_WAIT;
}

static uint32_t watch(FxHotPoll *poll, uint32_t trigger, int installed) {
    for (;;) {
        FxHotStatus status;
        const int valid = read_status(&status);
        const uint32_t step = fx_hot_poll(poll, valid ? &status : 0, fx_card_boot_clock_ms(0), trigger);
        if (step != FX_HOT_WAIT) return step;
        if (installed && (fx_card_port_boot_aborted() || (valid && status.state == STATE_SHUTTING)))
            return FX_HOT_POWER_OFF;
        if (fx_card_boot_wait_ms(0, POLL_MS) != FX_OK) return FX_HOT_TIMEOUT;
    }
}

/* The state word changes before ev 8 is posted, so a power-off that raced past
 * the control-page commit is always visible here. */
static int still_on(int installing_early) {
    FxHotStatus s;
    return read_status(&s) && !s.off_request && !s.off_queued &&
        (s.state == STATE_RUNNING || (installing_early && s.state == STATE_RESUMING));
}

/* ---- reinstall ---------------------------------------------------------- */

static uint32_t check_card(const FxHotPoll *poll) {
    if (!keep.package.valid) return poll->saw_no_card ? FX_HOT_OTHER_CARD : FX_HOT_DONE;
    const char *path = keep.package.dir_phase ? "A:\\FENESTRA\\BOOTPKG.BIN" : FX_Z63_PLUGIN_PREFIX "BOOTPKG.BIN";
    _Alignas(64) uint8_t header[FX_BPKG_HEADER_BYTES];
    uint32_t actual = 0u;
    const int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) return FX_HOT_NO_CARD;
    const uint32_t failed = fx_card_boot_read_native(0, fd, header, sizeof(header), &actual);
    if (fx_card_boot_close(0, fd) || failed || actual != sizeof(header)) return FX_HOT_NO_CARD;
    return memcmp(header + 72u, keep.package.digest, sizeof(keep.package.digest)) ? FX_HOT_OTHER_CARD : FX_HOT_DONE;
}

static _Atomic uint32_t *control(uintptr_t alias, uint32_t offset) {
    return (_Atomic uint32_t *)(alias + offset);
}

static void set_phase(uint32_t phase, uint32_t stage) {
    const uintptr_t alias = fx_card_boot_active_alias();
    atomic_store_explicit(control(alias, 20u), stage, memory_order_release);
    atomic_store_explicit(control(alias, 0u), phase, memory_order_release);
}

/* A card that is mounted again while the power-off is being cancelled (ev 25)
 * makes the Loader start a worker of its own: the page is clear, so to it this
 * looks like a first start. A second Port next to this one would find no memory
 * and leave the camera without a menu. The worker checks ABORT until it hands
 * over, and an install that sees ABORT changes nothing. Returns 0 when the
 * other Port is already in. */
static int stop_loader_worker(void) {
    const uintptr_t alias = keep.boot.alias_address ? (uintptr_t)keep.boot.alias_address
                                                    : fx_card_boot_active_alias();
    if (!fx_card_boot_control_ready() ||
        fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) != FX_OK) return 0;
    uint32_t phase = atomic_load_explicit(control(alias, 0u), memory_order_acquire);
    if (phase != 1u && phase != 3u) return 1; /* open_control judges the rest */
    if (atomic_fetch_or_explicit(control(alias, 4u), FX_BOOT_GATE_ABORT, memory_order_acq_rel) &
        (FX_BOOT_GATE_COMMITTING | FX_BOOT_GATE_COMMITTED)) return 0;
    for (uint32_t t = 0u; phase == 1u || phase == 3u; t += POLL_MS) {
        if (t >= LOADER_STOP_MS || fx_card_boot_wait_ms(0, POLL_MS) != FX_OK) return 0;
        phase = atomic_load_explicit(control(alias, 0u), memory_order_acquire);
    }
    if (*(const volatile uint64_t *)(alias + 8u) ||
        (atomic_load_explicit(control(alias, 4u), memory_order_acquire) & FX_BOOT_GATE_COMMITTED)) return 0;
    for (uint32_t off = 188u; off; off -= 4u)
        atomic_store_explicit(control(alias, off), 0u, memory_order_relaxed);
    atomic_store_explicit(control(alias, 0u), 0u, memory_order_release);
    return 1;
}

/* The page is zero after a clean undo, apart from what the Loader may add on
 * its own: a late phase from an interrupted boot and the mount latch. Rebuild
 * the fields the Loader writes at a cold start; phase goes last because it is
 * what makes the Loader's ev-8 handler raise ABORT. */
static int open_control(void) {
    if (!stop_loader_worker()) return 0;
    const uintptr_t alias = keep.boot.alias_address ? (uintptr_t)keep.boot.alias_address
                                                    : fx_card_boot_active_alias();
    if (!fx_card_boot_control_ready() ||
        fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) != FX_OK) return 0;
    uint32_t phase = atomic_load_explicit(control(alias, 0u), memory_order_acquire);
    if (phase == 1u || phase == 3u || phase > 4u ||
        atomic_load_explicit(control(alias, 4u), memory_order_acquire) ||
        *(const volatile uint64_t *)(alias + 8u)) return 0;
    *(volatile uint64_t *)(alias + 40u) = alias;
    atomic_store_explicit(control(alias, 16u), FX_BOOT_DRIVE_MAGIC | (uint32_t)(uint8_t)fx_z63_boot_drive(), memory_order_relaxed);
    atomic_store_explicit(control(alias, 20u), FX_BOOT_STAGE_PORT_INSTALL, memory_order_relaxed);
    atomic_store_explicit(control(alias, 24u), FX_OK, memory_order_relaxed);
    atomic_store_explicit(control(alias, 28u), FX_BOOT_LOADER_ABI, memory_order_relaxed);
    atomic_store_explicit(control(alias, 32u), keep.boot.loader_flags, memory_order_relaxed);
    atomic_store_explicit(control(alias, 48u), FX_BOOT_MOUNT_READY, memory_order_relaxed);
    atomic_store_explicit(control(alias, 4u), FX_BOOT_GATE_START_OPEN, memory_order_release);
    if (atomic_compare_exchange_strong_explicit(control(alias, 0u), &phase, 3u,
            memory_order_acq_rel, memory_order_acquire)) return 1;
    atomic_store_explicit(control(alias, 4u), 0u, memory_order_release);
    return 0;
}

static uint32_t reinstall(FxHotPoll *poll) {
    const int early = FX_Z63_RESUME_TRIGGER == 13;
    if (atomic_load_explicit(&heap_overflow, memory_order_acquire)) return FX_HOT_MEMORY;
    for (uint32_t t = 0u; !fx_z63_worker_threads_parked(); t += POLL_MS)
        if (t >= THREAD_WAIT_MS || fx_card_boot_wait_ms(0, POLL_MS) != FX_OK) return FX_HOT_THREADS;
    /* Before the card check, which takes longer than the Loader needs to load. */
    if (!still_on(early)) return FX_HOT_POWER_OFF;
    if (!stop_loader_worker()) return FX_HOT_CONTROL;
    uint32_t card = early ? FX_HOT_DONE : check_card(poll);
    /* Before the commit nothing is changed, so a new power-off needs no undo. */
    if (!still_on(early)) return FX_HOT_POWER_OFF;
    if (card != FX_HOT_DONE) return card;

    const uint32_t began = (uint32_t)fx_card_boot_clock_ms(0);
    atomic_store_explicit(&keep.busy, 1u, memory_order_release);
    atomic_store_explicit(&keep.undo, UNDO_IDLE, memory_order_release);
    uint32_t reason = FX_HOT_CONTROL;
    if (open_control()) {
        reason = FX_HOT_POWER_OFF;
        if (still_on(early)) {
            reset_image();
            fx_z63_startup_adopt_settings();
            reason = fx_card_port_install(&keep.boot) == FX_OK ? FX_HOT_DONE : FX_HOT_INSTALL;
            if (early && reason == FX_HOT_DONE) {
                *poll = (FxHotPoll){.seen_off = 1u, .saw_no_card = poll->saw_no_card};
                reason = watch(poll, 16u, 1);
                if (reason == FX_HOT_GO) reason = check_card(poll);
            }
            if (reason == FX_HOT_DONE && !still_on(0)) reason = FX_HOT_POWER_OFF;
            if (reason == FX_HOT_DONE) {
                keep.card_stayed = !poll->saw_no_card;
                set_phase(3u, FX_BOOT_STAGE_PORT_ATTACH);
                if (fx_card_port_attach() != FX_OK) reason = FX_HOT_ATTACH;
            }
            if (reason == FX_HOT_DONE && !fx_card_port_boot_aborted() && still_on(0)) {
                set_phase(4u, FX_BOOT_STAGE_COMPLETE);
                keep.info.began_ms = began;
                ++keep.info.count;
                atomic_store_explicit(&keep.busy, 0u, memory_order_release);
                return FX_HOT_DONE;
            }
        }
        /* A power-off explains any later failure; anything else is final. */
        if (!still_on(early)) reason = FX_HOT_POWER_OFF;
        else if (reason == FX_HOT_DONE) reason = FX_HOT_ATTACH;
        fx_z63_startup_settings_ended();
        atomic_store_explicit(&keep.busy, 0u, memory_order_release);
        fx_z63_port_undo();
        if (atomic_load_explicit(&keep.undo, memory_order_acquire) == UNDO_DIRTY) {
            fx_z63_startup_stop_again(fx_z63_port_state());
            fx_z63_port_undo();
        }
        if (atomic_load_explicit(&keep.undo, memory_order_acquire) != UNDO_CLEAN) return FX_HOT_UNDO_DIRTY;
        return reason;
    }
    atomic_store_explicit(&keep.undo, UNDO_CLEAN, memory_order_release);
    atomic_store_explicit(&keep.busy, 0u, memory_order_release);
    return reason;
}

/* No card write for a give-up: leave the reason in the retained power-cycle
 * record (sd_flags bits 24..31), which the next start prints in BOOTREC. */
static void note_give_up(uint32_t reason) {
    keep.info.reason = reason;
    const uintptr_t alias = fx_card_boot_active_alias();
    if (!fx_card_boot_control_ready() ||
        fx_card_boot_ensure_alias(FX_BOOT_CONTROL_ADDRESS, alias) != FX_OK) return;
    FxBootPcRecord *record = (FxBootPcRecord *)(alias + FX_BOOT_PC_RECORD_OFFSET);
    if (atomic_load_explicit(control(alias, 0u), memory_order_acquire) ||
        record->magic != FX_BOOT_PC_RECORD_MAGIC) return;
    record->sd_flags = (record->sd_flags & UINT32_C(0x00ffffff)) | reason << 24;
    fx_card_boot_clean_poc((uintptr_t)record, (uint32_t)sizeof(*record));
}

/* The ev-8 path waits about two seconds for the Port's threads. One that needed
 * longer kept every code page in place, and nobody came back for them. This
 * thread does, as soon as the last of the others has ended. */
static int undo_late(void) {
    uint64_t last = fx_card_boot_clock_ms(0);
    for (uint32_t waited = 0u; !fx_z63_worker_threads_parked() || !fx_card_port_wait_attach_idle(0u);
         waited += POLL_MS) {
        if (waited >= LATE_UNDO_MS || fx_card_boot_wait_ms(0, POLL_MS) != FX_OK) return 0;
        const uint64_t now = fx_card_boot_clock_ms(0);
        if (now < last || now - last > FROZEN_MS) return 0; /* see fx_hot_poll */
        last = now;
    }
    for (uint32_t tries = 0u; tries < LATE_UNDO_TRIES; ++tries) {
        fx_z63_startup_stop_settled(fx_z63_port_state());
        fx_z63_port_undo();
        if (atomic_load_explicit(&keep.undo, memory_order_acquire) == UNDO_CLEAN) return 1;
        if (fx_card_boot_wait_ms(0, IDLE_POLL_MS) != FX_OK) return 0;
    }
    return 0;
}

int fx_hot_resume_wait(void) {
    for (;;) {
        uint32_t undo;
        while ((undo = atomic_load_explicit(&keep.undo, memory_order_acquire)) != UNDO_CLEAN) {
            if (undo == UNDO_DIRTY) {
                if (!undo_late()) { note_give_up(FX_HOT_UNDO_DIRTY); return 0; }
                continue;
            }
            if (fx_card_boot_wait_ms(0, IDLE_POLL_MS) != FX_OK) return 0;
        }
        if (!keep.captured) { note_give_up(FX_HOT_NOT_CAPTURED); return 0; }
        /* Only a power-off undoes the Port, and the state word changes before
         * that starts. A quick cancel can be over by now, so do not wait to see
         * the power-off itself. */
        FxHotPoll poll = {.seen_off = 1u};
        uint32_t reason = watch(&poll, FX_Z63_RESUME_TRIGGER, 0);
        if (reason == FX_HOT_GO) reason = reinstall(&poll);
        if (reason == FX_HOT_DONE) { keep.info.reason = reason; return 1; }
        if (reason != FX_HOT_POWER_OFF) { note_give_up(reason); return 0; }
    }
}

void fx_hot_resume_info(FxHotInfo *out) { *out = keep.info; }
