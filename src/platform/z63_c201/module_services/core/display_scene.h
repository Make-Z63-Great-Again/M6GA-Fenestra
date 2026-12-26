/* camera.display.scene v1 for cameras whose own screen layer is drawn into, the part that is the same on every one.
 *
 * It takes global scenes of filled rectangles on a transparent background, and paints them into the buffer of the
 * camera's own overlay layer when the camera shows it. Only places the camera left fully transparent are painted, so
 * a scene is always under the camera's own icons, menus and messages, and what is painted can be taken out again
 * without a copy. A Port adds the binding, a call at its layer switch and the functions of the first section. */
#ifndef FENESTRA_DISPLAY_SCENE_H
#define FENESTRA_DISPLAY_SCENE_H
#include "fenestra_platform.h"
#include "port_scene_view.h"

enum {
    DS_COMMANDS = 32u,          /* of one scene, the clear included */
    DS_PIXELS = 32768u,         /* all rectangles together: bounds the work of one frame */
    DS_BUFFERS = 6u,            /* screen buffers in turn */
    DS_CLIENTS = 4u,            /* concurrent client layer slots */
    DS_ALPHA = 0xf3u            /* of our pixels: tells them from the camera's (0 clear, 255 solid) */
};

/* ---- from the Port ---- */
/* 4:2:2, Y0 Y1 U V, full range, and an alpha byte per pixel. The whole layer is ordinary memory, readable and
 * writable. */
typedef struct { uint8_t *colour, *alpha; uint32_t colour_stride, alpha_stride; } DsLayer;
typedef struct { uint16_t x, y, w, h; } DsArea;
extern const uint16_t ds_cam_width, ds_cam_height;               /* the layer, even */
/* The buffer that is shown, or about to be. unit: what ds_layer_switch() was called with, or 0 for the screen in use. */
int ds_cam_layer(uint64_t unit, DsLayer *layer);
int ds_cam_live(DsArea *picture);               /* 1: live view is on the screen, and this is where */
/* Write back and drop the cached lines of an area: before it is read, so that what the display engine drew is seen,
 * and after it was painted. ds_cam_barrier ends a series of them. */
void ds_cam_cache(const DsLayer *layer, const DsArea *area);
void ds_cam_barrier(void);
uint64_t ds_cam_ticks(void);
uint64_t ds_cam_tick_rate(void);

/* ---- for the Port ---- */
FxResult ds_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a);
void ds_hide(uint64_t token);                    /* as HIDE, when the module may not call any more */
/* From the firmware's display task when a buffer that it has finished is put on the screen. Never waits. */
void ds_layer_switch(uint64_t unit);
int ds_active(void);                            /* 0: ds_layer_switch has nothing to do */
/* For another service that draws into the same layer. Neither takes a lock.
 * ds_mark: 1 if these two pixels (Y0 Y1 U V and two alpha bytes) look like the present scene's. ds_disturbed: such
 * pixels may be gone from the shown buffer; the module's next call paints them again where the place is clear. */
int ds_mark(const uint8_t *colour, const uint8_t *alpha);
void ds_disturbed(void);
#endif
