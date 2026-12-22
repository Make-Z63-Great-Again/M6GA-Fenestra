#ifndef FX_Z63_C201_BOOT_TIMING_H
#define FX_Z63_C201_BOOT_TIMING_H
#include <stdint.h>
#include "fenestra.h"

#ifndef FX_Z63_DEV_DIAG
#if defined(__aarch64__)
#define FX_Z63_DEV_DIAG 0
#else
#define FX_Z63_DEV_DIAG 1
#endif
#endif

/* Boot phase stopwatch. Each slot keeps the elapsed milliseconds (or counter)
 * of one named phase so a real-camera boot can be read back from
 * A:\FENESTRA\LOADTIME.TXT. */
enum {
    FX_T_GATE_BOOT,      /* first gate boot: feature arm + GATE.CFG */
    FX_T_FONT_BOOT,      /* first ZH_CN.HIF load */
    FX_T_JOURNAL,        /* startup FLAG/CFG0/CFG1 inspect + activate (window+catalog+workers) */
    FX_T_WAIT_WINDOW,    /* wait for the stock worker-claim window */
    FX_T_CATALOG,        /* PLUGINS directory + BOOTPKG.BIN / header preflight */
    FX_T_WORKERS,        /* priority worker launch/wait (+ arm) */
    FX_T_SETTINGS,       /* settings worker start + R3D/ProRes probes */
    FX_T_ATTACH_TOTAL,   /* whole attach() */
    FX_T_APP_GATE,       /* APP_READY gate/font retry */
    FX_T_MENU_INSTALL,   /* APP_READY menu build (+LUT rescan) */
    FX_T_APP_TOTAL,      /* whole APP_READY handler */
    FX_T_LUT_CFG,        /* LUT.CFG read + scan + apply saved cube */
    FX_T_LUT_CUBE,       /* parse of the selected .cube from card */
    FX_T_LUT_SCAN,       /* LUTS directory enumeration */
    FX_T_PRECAP,         /* ms since boot when rawprec entered (0 if absent) */
    FX_T_MENU_MS,        /* ms since boot when menu install finished */
    FX_T_WORKERS_BG,     /* ms from workers start until last bg worker finished */
    FX_T_PKG_STATUS,     /* FxZ63BootPkg status code (1=ok, 2=missing, ...) */
    FX_T_PKG_BYTES,      /* BOOTPKG.BIN bytes read */
    FX_T_PKG_PEAK,       /* peak temporary RAM allocated for BOOTPKG.BIN */
    FX_T_CARD_OPS,       /* total file open+read+close calls */
    FX_T_CARD_OPEN_OPS,  /* total file open calls */
    FX_T_CARD_READ_OPS,  /* total file read calls */
    FX_T_CARD_CLOSE_OPS, /* total file close calls */
    FX_T_CARD_BYTES,     /* total bytes read through fx_card_boot_read_native */
    FX_T_CARD_DIR_OPS,   /* total dir open+next+close calls */
    FX_T_CARD_OPEN_MS,   /* cumulative ms inside open() */
    FX_T_CARD_READ_MS,   /* cumulative ms inside read() */
    FX_T_CARD_CLOSE_MS,  /* cumulative ms inside close() */
    FX_T_CARD_DIR_MS,    /* cumulative ms inside dir calls */
    FX_T_W_CREATE_SPAN,  /* last - first worker create ms */
    FX_T_W_RUN_DELAY,    /* max(first_run - create) ms */
    FX_T_W_FIRST_RUN,    /* boot ms when earliest worker began run() */
    FX_T_W_FIRST_DONE,   /* boot ms when earliest worker finished load */
    FX_T_W_LAST_DONE,    /* boot ms when latest worker finished load */
    FX_T_W_FIRST_ENTER,  /* boot ms when earliest worker entered EL0 */
    FX_T_W_LAST_ENTER,   /* boot ms when latest worker entered EL0 */
    FX_T_W_OPEN_MAX,     /* max single worker open() ms */
    FX_T_W_READ_MAX,     /* max single worker read() ms */
    FX_T_W_CLOSE_MAX,    /* max single worker close() ms */
    FX_T_W_ADMIT_MAX,    /* max(enter - load_done) ms */
    FX_T_SYNC_STATUS,    /* camera bootpkg sync status (1=ok, 2=skipped, 3=pending, ...) */
    FX_T_SYNC_WRITES,    /* write calls in last camera bootpkg rebuild */
    FX_T_SYNC_BYTES,     /* bytes written in last camera bootpkg rebuild */
    FX_T_SYNC_PEAK,      /* peak temp RAM bytes in last camera bootpkg rebuild */
    FX_T_SLOTS
};

#if FX_Z63_DEV_DIAG
/* Marks the start of a phase; fx_z63_timing_end(slot) stores its duration. */
/* FX_OK when the stage table reached the card; diagnostics never change boot. */
FxResult fx_z63_bootdiag_write(const char *stage);
void fx_z63_bootdiag_enable(void);
void fx_z63_bootdiag_set_app_ready(uint32_t app_ready, uint32_t ar_src,
                                   uint32_t t_ms, uint32_t diag_step);
void fx_z63_timing_begin(void);
void fx_z63_timing_end(uint32_t slot);
/* Absolute ms/counter (uint32) for a value that is not a begin/end pair. */
void fx_z63_timing_set(uint32_t slot, uint32_t ms);
uint32_t fx_z63_timing_get(uint32_t slot);
/* Writes every slot as "name=ms" lines, then one "workers=a,b,c" line of the
 * per-module load times (count may be 0); silently keeps going when the card
 * cannot take the file so diagnostics never change boot behaviour. */
FxResult fx_z63_timing_write(const uint32_t *worker_ms, uint32_t count);
#endif
#endif
