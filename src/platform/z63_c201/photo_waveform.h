#ifndef FENESTRA_Z63_PHOTO_WAVEFORM_H
#define FENESTRA_Z63_PHOTO_WAVEFORM_H

#include "photo_waveform_core.h"
#include <stdatomic.h>
#include <stdint.h>

struct FxZ63PortState;

typedef struct {
    uint32_t valid;
    uintptr_t unit;
    uint32_t ox, oy, w, h;
    uint32_t sw, sh;
} FxZ63WfSavedBox;

typedef struct {
    uint64_t y_bus;
    uint64_t uv_bus;
    uint32_t width;
    uint32_t height;
    uint32_t y_stride;
    uint32_t uv_stride;
    uint32_t unit;
    uint32_t key;
    uint32_t wfw;
    uint32_t wfh;
    uint32_t mode;
    uint32_t size;
    uint32_t position;
    uint32_t transparency;
    uint32_t swap_uv;
    uint32_t full_range;
    uint32_t gen;
} FxZ63WfSnapshot;

typedef struct {
    _Atomic uint32_t mode;         /* PwfMode, DEFAULT_OFF = 0 */
    _Atomic uint32_t size;         /* PwfSize, default = STANDARD (0) */
    _Atomic uint32_t position;     /* PwfPosition, default = BOTTOM_RIGHT (0) */
    _Atomic uint32_t transparency; /* 1..3, default = 2 */
    _Atomic uint32_t busy;         /* foreground hook reentrancy guard */
    _Atomic uint32_t swap_uv;      /* 0=NV12, 1=NV21 (tunable for bring-up) */
    _Atomic uint32_t full_range;   /* 1=0..255, 0=16..235 */
    uint64_t next_ms;
    PwfScratch *scratch;
    uint8_t *rgba_buf;
    uint8_t *yuv_buf[2];           /* double-buffered packed YUV422 caches */
    uint8_t *alpha_buf[2];         /* double-buffered packed alpha caches */
    uint32_t double_buf;           /* 1 if slot [1] allocated, else 0 */
    /* Seqlock snapshot written by display hook, read by background worker. */
    _Atomic uint32_t snap_seq;
    _Atomic uint32_t snap_valid;
    _Atomic uint32_t snap_gen;
    FxZ63WfSnapshot snap;
    /* Double-buffered front output written by worker, copied by display hook. */
    _Atomic uint32_t front_valid;
    _Atomic uint32_t front_idx;    /* 0 or 1 */
    _Atomic uint32_t blit_idx;     /* 0=idle, 1=reading buf[0], 2=reading buf[1] */
    _Atomic uint32_t front_gen;
    uint32_t front_key;
    uint32_t front_w, front_h;
    _Atomic uint32_t worker_ready; /* 1 once background task spawned */
    FxZ63WfSavedBox saved[2];      /* per DISP unit (0x15480000, 0x15484000) */
    uint32_t last_slot_w, last_slot_h;
    uint32_t last_unit;            /* diagnostic: last DISP base seen */
    uint32_t last_skip;            /* diagnostic: reason code for last skip */
    uint32_t last_fmt;             /* diagnostic: last slot0 fmt reg */
    uint32_t last_nv_ctrl;         /* diagnostic: last r[0x200] & 31 */
    uint32_t frames_drawn;
    uint32_t frames_rendered;
    /* Per-DISP-unit hit counters & register snapshots for USB read-only diag (op 12). */
    uint32_t hits_u0_s0, hits_u0_s1;
    uint32_t hits_u1_s0, hits_u1_s1;
    uint32_t u0_fmt, u0_roi, u0_ext, u0_nv, u0_out, u0_in;
    uint32_t u1_fmt, u1_roi, u1_ext, u1_nv, u1_out, u1_in;
} FxZ63PhotoWaveform;

/* Read-only diagnostic snapshot (128 bytes LE) for USB FXP2 op 12. */
uint32_t fx_z63_photo_waveform_diag(uint8_t out[128]);

/* Read-only atomic mirror checked by photo_waveform_routes.S fast path. */
extern _Atomic uint32_t fx_z63_wf_armed;

void fx_z63_photo_waveform_init(struct FxZ63PortState *port);
void fx_z63_photo_waveform_stop(struct FxZ63PortState *port);
/* Background settings-worker poll: loads A:\FENESTRA\PWF.CFG once after APP_READY
 * and persists dirty setting changes asynchronously via atomic rename. */
void fx_z63_photo_waveform_persist_poll(struct FxZ63PortState *port);

/* Menu cycling actions (all DEFAULT_OFF / fail-closed when master is off). */
uint32_t fx_z63_photo_waveform_cycle_mode(struct FxZ63PortState *port);
uint32_t fx_z63_photo_waveform_cycle_size(struct FxZ63PortState *port);
uint32_t fx_z63_photo_waveform_cycle_position(struct FxZ63PortState *port);
uint32_t fx_z63_photo_waveform_cycle_transparency(struct FxZ63PortState *port);

/* Getters for menu label rendering. */
uint32_t fx_z63_photo_waveform_get_mode(const struct FxZ63PortState *port);
uint32_t fx_z63_photo_waveform_get_size(const struct FxZ63PortState *port);
uint32_t fx_z63_photo_waveform_get_position(const struct FxZ63PortState *port);
uint32_t fx_z63_photo_waveform_get_transparency(const struct FxZ63PortState *port);

/* Hook entry called from photo_waveform_routes.S before stock 0x402b39c4. */
void fx_z63_wf_on_layer_request(void *device, uint32_t request);

#endif /* FENESTRA_Z63_PHOTO_WAVEFORM_H */
