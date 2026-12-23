#ifndef FENESTRA_Z63_HOT_RESUME_H
#define FENESTRA_Z63_HOT_RESUME_H

/* Bring the Port back after a power-off that the user cancelled.
 *
 * Ev 8 removes every stock-side change, and the stock firmware re-sends none
 * of the boot events when the power-off is cancelled, so nothing would install
 * the Port again. The Port image, its heap blocks and its parked threads are
 * still there. The settings worker, which only touches Port memory while the
 * camera is stock, watches the system state word. Once the cancel has run to
 * completion it resets the Port image to its load-time contents and runs the
 * ordinary install and attach again. Anything unexpected leaves the camera
 * stock until the next real start. */

#include "../../card_boot_native.h"
#include "boot_package_cache.h"

struct FxZ63PortState;

/* Variables that outlive the image reset. The linker script places this
 * section, and the Core import table, in front of __fx_rw_reset_begin. */
#define FX_HOT_KEEP __attribute__((section(".bss.fx_keep")))

/* 16: reinstall once the camera is back in its running state (event 16 seen).
 * 13: hang the entries back while it is still resuming, start plugins at 16. */
#ifndef FX_Z63_RESUME_TRIGGER
#define FX_Z63_RESUME_TRIGGER 16
#endif

enum {
    FX_HOT_NONE = 0u,
    FX_HOT_DONE = 1u,
    FX_HOT_NOT_CAPTURED = 2u,
    FX_HOT_UNDO_DIRTY = 3u,   /* ev 8 could not give everything back */
    FX_HOT_BAD_STATE = 4u,    /* state word unreadable or out of range */
    FX_HOT_CLOCK = 5u,        /* this thread was frozen: RAM was suspended */
    FX_HOT_TIMEOUT = 6u,
    FX_HOT_NO_CARD = 7u,
    FX_HOT_OTHER_CARD = 8u,
    FX_HOT_THREADS = 9u,      /* a plugin thread has not parked */
    FX_HOT_MEMORY = 10u,      /* allocation ledger overflow */
    FX_HOT_CONTROL = 11u,
    FX_HOT_INSTALL = 12u,
    FX_HOT_ATTACH = 13u,
    FX_HOT_POWER_OFF = 14u,   /* switched off again; keep watching */
};

typedef struct {
    uint32_t state;           /* 0 starting, 1 running, 2 shutting, 3 resuming */
    uint32_t off_request;     /* power-off accepted for the running state */
    uint32_t off_queued;      /* power-off queued behind a cancel */
    uint32_t flags;           /* any phase flag of the current cycle still set */
    uint32_t card;            /* 2 mounted, 0 empty slot */
} FxHotStatus;

typedef struct {
    uint64_t began_ms, last_ms;
    uint32_t stable, bad, seen_off, saw_no_card, started;
} FxHotPoll;

enum { FX_HOT_WAIT = 0u, FX_HOT_GO = 1u }; /* otherwise a give-up reason */
/* One watcher step. status is NULL when the words could not be read. */
uint32_t fx_hot_poll(FxHotPoll *poll, const FxHotStatus *status, uint64_t now,
                     uint32_t trigger);

typedef struct { uint32_t count, reason, began_ms; } FxHotInfo;
void fx_hot_resume_info(FxHotInfo *out);

/* Called by fx_card_port_install before it changes anything. */
void fx_hot_resume_capture(const FxCardPayloadBoot *boot);
/* A reinstall is running: the ev-8 path waits for it like for an attach. */
int fx_hot_resume_busy(void);
/* During a reinstall: 1 with the last session's verified package record when
 * the card never left the slot and still carries that package. */
int fx_hot_resume_same_card(const uint8_t digest[32], FxZ63BootPkgMeta *meta);

/* One undo at a time. begin returns 0 when another thread is already doing it,
 * after waiting for that thread (bounded). */
int fx_hot_resume_undo_begin(void);
void fx_hot_resume_undo_end(int clean);

/* Settings worker, after its session ended. Returns 1 after a reinstall, 0 to
 * let the thread end. */
int fx_hot_resume_wait(void);

/* Allocation ledger used by fx_card_boot_allocate/release. */
void *fx_hot_heap_reuse(uint32_t bytes);
void fx_hot_heap_note(void *memory, uint32_t bytes);
/* Removes the block from the ledger; its owner keeps track of it itself. */
void fx_hot_heap_forget(void *memory);
uint32_t fx_hot_heap_held(void);

/* module_worker.c: 1 when every plugin thread is parked and reusable. */
int fx_z63_worker_threads_parked(void);
/* startup.c: the calling thread stays the settings worker of the new session. */
void fx_z63_startup_adopt_settings(void);
void fx_z63_startup_settings_ended(void);
/* activation.c */
void fx_z63_startup_stop_again(struct FxZ63PortState *);
void fx_z63_startup_stop_settled(struct FxZ63PortState *);
/* card_port_install.c */
int fx_card_port_wait_attach_idle(uint32_t max_ms);
/* port.c */
void fx_z63_port_undo(void);

#endif
