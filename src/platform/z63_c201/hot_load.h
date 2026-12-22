#ifndef FENESTRA_Z63_HOT_LOAD_H
#define FENESTRA_Z63_HOT_LOAD_H

/* Load, replace and unload plugins without a restart (docs/z63-c201-hot-load.md).
 *
 * Any thread may post a request; that only stores a word. The settings worker
 * does the work in small steps, one plugin at a time, and nothing happens
 * unless a request was posted. */

#include <stdint.h>
#include "port.h"

enum {
    /* Make the running set match the switches and the files on the card. */
    FX_Z63_HOT_APPLY = 1u,
    /* One plugin, named by its file without ".wlm". STOP lasts until LOAD,
     * RELOAD, APPLY or the next start; RELOAD also restarts an unchanged file. */
    FX_Z63_HOT_LOAD = 2u,
    FX_Z63_HOT_STOP = 3u,
    FX_Z63_HOT_RELOAD = 4u,
    /* Measurement only: largest block the stock heap can serve right now. */
    FX_Z63_HOT_PROBE = 5u,
};

enum {
    FX_Z63_HOT_OK = 0u,
    FX_Z63_HOT_ERR_ARGUMENT,  /* unknown request, no such plugin, or switched off */
    FX_Z63_HOT_ERR_NOT_READY, /* camera still starting, no card, switching off */
    FX_Z63_HOT_ERR_BUSY,      /* recording, taking pictures, or already at work */
    FX_Z63_HOT_ERR_CARD,      /* the directory could not be read */
    FX_Z63_HOT_ERR_FILE,      /* new file unreadable, damaged or not for this Port */
    FX_Z63_HOT_ERR_NO_COPY,   /* the running version could not be secured first */
    FX_Z63_HOT_ERR_MEMORY,
    FX_Z63_HOT_ERR_START,     /* the new version failed to run */
    FX_Z63_HOT_ERR_RESTART,   /* memory or hooks stay until the camera restarts */
};

/* What the menu line says. */
enum { FX_Z63_HOT_UI_IDLE = 0u, FX_Z63_HOT_UI_WORKING, FX_Z63_HOT_UI_DONE, FX_Z63_HOT_UI_FAILED,
       FX_Z63_HOT_UI_RESTART, FX_Z63_HOT_UI_REFUSED };

typedef struct {
    uint32_t requests;      /* finished requests */
    uint32_t loads;         /* plugins started, replacements included */
    uint32_t replaced;
    uint32_t unloads;
    uint32_t failed;        /* plugins that did not reach the wanted state */
    uint32_t rolled_back;   /* of those, old version running again */
    uint32_t needs_restart; /* plugins whose memory is stuck until a restart */
    uint32_t last_error;    /* FX_Z63_HOT_* of the last failure, 0 if the last request was clean */
    uint32_t detail;        /* FxResult behind last_error */
    uint32_t active;
    uint32_t workers;
    uint32_t heap_reserved;
    uint32_t max_free;      /* result of FX_Z63_HOT_PROBE */
    uint32_t ui;
} FxZ63HotSnapshot;

uint32_t fx_z63_hot_request(FxZ63PortState *, uint32_t op, const char *id);
/* Why a request would be refused now, or FX_Z63_HOT_OK. */
uint32_t fx_z63_hot_refusal(const FxZ63PortState *);
void fx_z63_hot_tick(FxZ63PortState *);
void fx_z63_hot_snapshot(const FxZ63PortState *, FxZ63HotSnapshot *);
uint32_t fx_z63_hot_ui(void);

#endif
