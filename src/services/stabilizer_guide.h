/* camera.stabilizer.guide v1 (port_stabilizer_guide.h), the part that is the same on every camera.
 *
 * stabilizer_guide.c has the settings, the events, the overlay and the keeper, and knows no address, register or
 * chip value. A Port adds the binding, the places in its firmware and the functions of the first section below. */
#ifndef FENESTRA_STABILIZER_GUIDE_H
#define FENESTRA_STABILIZER_GUIDE_H
#include "fenestra_platform.h"
#include "port_stabilizer_guide.h"

/* room for any camera; a request to the chip is never longer than a chunk */
enum { SG_BLOCK_MAX = 0x1000u, SG_CHUNK = 0x80u, SG_PIECES_MAX = 8u, SG_PIECE_MAX = 40u };

/* ---- from the Port ---- */
/* One stretch of the chip's running parameters that belongs to a setting (SG_HOLD_CENTER or SG_SLOW_DRIFT). Whole
 * 16-bit words, at most SG_PIECE_MAX bytes. Piece 0 belongs to SG_HOLD_CENTER; the keeper looks at it. */
typedef struct { uint16_t at, bytes; uint32_t setting; } SgPiece;
typedef struct {
    uint32_t block_bytes, piece_count;          /* the parameter block: a multiple of SG_CHUNK */
    const SgPiece *piece;
    uint32_t layer_width, layer_height;
} SgCamera;
extern const SgCamera sg_camera;

/* The chip's own values. They must outlive whatever resets the Port while the camera stays on: without them nothing
 * could be put back. Zero after a real start. */
typedef struct {
    uint32_t magic, touched;                    /* touched: pieces that may hold the Port's values */
    uint8_t block[SG_BLOCK_MAX];
} SgKept;
extern SgKept sg_cam_kept;

uint64_t sg_cam_ticks(void);                    /* the clock of the events: only goes forward ... */
uint64_t sg_cam_tick_rate(void);                /* ... ticks per second, at least 1000 */
void sg_cam_flush(const void *memory, uint32_t bytes);           /* so that the display sees what was written */

/* is this the block whose layout the Port knows? */
int sg_cam_block_known(const uint8_t *block);
/* The Port's values for a piece, from the chip's own. */
enum { SG_OWN_GOOD = 0, SG_OWN_UNKNOWN, SG_OWN_CHANGED };      /* CHANGED: these are not the chip's own any more */
int sg_cam_ours(uint32_t piece, const uint8_t *own, uint8_t *ours);
/* The two requests to the chip, always inside the parameter block and never to its flash. 1: sent, and
 * sg_chip_answered() will be called. hook: called from the stabiliser task itself. The memory stays until the answer. */
int sg_cam_read(uint32_t at, uint32_t bytes, uint8_t *to, int hook);
int sg_cam_write(uint32_t at, uint32_t bytes, const uint8_t *from, int hook);
int sg_cam_write_ahead(uint32_t piece, const uint8_t *from);    /* into the queue before an exposure command; no answer */
int sg_cam_chip_ready(void);
uint32_t sg_cam_routes(int32_t *detail);                         /* SG_FINE or why the hooks cannot work */
int sg_cam_pixel_shift(void);
/* accept: exposure commands are not refused while one of our requests runs. steady: pixel-shift frames are
 * stabilised. Both 0 at the start and while the service is off. */
void sg_cam_accept(int on);
void sg_cam_steady(int on);
/* The buffer of the screen layer that is shown, or about to be: only when it is as expected and the area is
 * writable. 4:2:2, Y0 Y1 U V, with an alpha byte per pixel. unit: what sg_layer_switch() was called with, or 0. */
typedef struct { uint8_t *colour, *alpha; uint32_t colour_stride, alpha_stride; } SgLayer;
int sg_cam_layer(uint64_t unit, const SgOverlay *area, SgLayer *layer);
/* Two pixels that another service of the Port painted into the same layer: they stay where the overlay is clear, and do
 * not make a menu. A Port without such a service answers 0. sg_cam_painted: the overlay was changed in a buffer that is
 * already shown, so pixels like these may be missing now. */
int sg_cam_mark(const uint8_t *colour, const uint8_t *alpha);
void sg_cam_painted(void);

/* ---- for the Port ---- */
FxResult sg_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void sg_stop(void);
void sg_tick(void);                                              /* 20 times a second or more, from a task that may wait for a lock */
/* From the firmware's tasks. None of them waits. */
uint32_t sg_live(void);                                          /* settings in effect; 0 while off */
void sg_exposure(uint32_t exposure_us);
void sg_report(const int16_t motion[3], const int16_t position[3]);
int sg_blank(void);                                              /* dark screen asked for: 1 leave it out */
void sg_show(void);
int sg_keep_planes(void);                                        /* the exposure's blanking was left out just now */
void sg_layer_switch(uint64_t unit);
void sg_chip_answered(int good);
typedef struct { uint32_t sport_as_normal, shift_as_normal, shift_screen_kept; } SgCounts;
extern SgCounts sg_counts;

#endif
