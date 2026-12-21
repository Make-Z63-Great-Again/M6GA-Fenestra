#ifndef FX_Z63_C201_BOOT_TIMING_H
#define FX_Z63_C201_BOOT_TIMING_H
#include <stdint.h>
#include "fenestra.h"

/* Boot phase stopwatch. Each slot keeps the elapsed milliseconds of one named
 * phase so a real-camera boot can be read back from A:\FENESTRA\LOADTIME.TXT. */
enum {
    FX_T_GATE_BOOT,      /* first gate boot: feature arm + GATE.CFG */
    FX_T_FONT_BOOT,      /* first ZH_CN.HIF load */
    FX_T_JOURNAL,        /* startup FLAG/CFG0/CFG1 inspect + activate (window+catalog+workers) */
    FX_T_WAIT_WINDOW,    /* wait for the stock worker-claim window */
    FX_T_CATALOG,        /* PLUGINS directory + header preflight */
    FX_T_WORKERS,        /* start all workers + wait until each entered */
    FX_T_SETTINGS,       /* settings worker start + R3D/ProRes probes */
    FX_T_ATTACH_TOTAL,   /* whole attach() */
    FX_T_APP_GATE,       /* APP_READY gate/font retry */
    FX_T_MENU_INSTALL,   /* APP_READY menu build (+LUT rescan) */
    FX_T_APP_TOTAL,      /* whole APP_READY handler */
    FX_T_LUT_CFG,        /* LUT.CFG read + scan + apply saved cube */
    FX_T_LUT_CUBE,       /* parse of the selected .cube from card */
    FX_T_LUT_SCAN,       /* LUTS directory enumeration */
    FX_T_SLOTS
};

/* Marks the start of a phase; fx_z63_timing_end(slot) stores its duration. */
/* FX_OK when the stage table reached the card; diagnostics never change boot. */
FxResult fx_z63_bootdiag_write(const char *stage);
void fx_z63_bootdiag_enable(void);
void fx_z63_bootdiag_set_app_ready(uint32_t app_ready, uint32_t ar_src,
                                   uint32_t t_ms, uint32_t diag_step);
void fx_z63_timing_begin(void);
void fx_z63_timing_end(uint32_t slot);
/* Absolute ms (uint32) for a value that is not a begin/end pair. */
void fx_z63_timing_set(uint32_t slot, uint32_t ms);
uint32_t fx_z63_timing_get(uint32_t slot);
/* Writes every slot as "name=ms" lines, then one "workers=a,b,c" line of the
 * per-module load times (count may be 0); silently keeps going when the card
 * cannot take the file so diagnostics never change boot behaviour. */
FxResult fx_z63_timing_write(const uint32_t *worker_ms, uint32_t count);
#endif
