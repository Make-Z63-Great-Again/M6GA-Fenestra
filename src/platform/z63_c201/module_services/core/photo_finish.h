/* camera.photo.finish v1 and camera.photo.log v1 (port_photo_finish.h), the part that is the same on every camera:
 * the registered modules and their order, the wait of the camera's photo task and its limits, the copies of rows,
 * and which shots were developed as log.
 *
 * A Port adds the bindings and one place in its photo pipeline, after a picture is finished and before it is
 * compressed; for the log service also the place where the tone of a shot is chosen. */
#ifndef FENESTRA_PHOTO_FINISH_H
#define FENESTRA_PHOTO_FINISH_H
#include "fenestra_platform.h"
#include "port_photo_finish.h"

/* The module's side. op: FX_RESOURCE_ATTACH, _CALL or another, which ends the use. Up to eight users at once. */
FxResult fx_photo_finish(uint32_t op, FxPlatformOwner *owner, uint64_t token, const FxServiceRequest *q, FxServiceReply *a);
int fx_photo_defer_stop(FxPlatformOwner *owner);
FxResult fx_photo_log_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_photo_log_stop(void);

/* A pipeline can bring the same photo twice. FIRST: remember it when it was handled; AGAIN: leave it out if it was
 * handled a moment ago; ONCE: neither. */
enum { FX_PHOTO_ONCE, FX_PHOTO_FIRST, FX_PHOTO_AGAIN };
typedef struct {
    /* step, format, posture, width, height; refused: why this picture cannot be given to a module, or 0 */
    FxPhotoPicture picture;
    uint8_t *y, *c;                          /* 8 bit 4:2:2 planes, luma and chroma pairs, at the picture's corner */
    uint32_t y_stride, c_stride;
    uint64_t photo;                          /* the same number while one photo is developed and finished, or 0 */
    uint64_t memory;                         /* the camera's memory of this picture, to know it again */
    uint32_t pass;                           /* FX_PHOTO_ONCE.. */
    uint32_t burst;                          /* 1: the camera takes a series; such a photo is never held */
} FxPhotoFound;
/* 1 while a module is registered: the Port need not look at a picture otherwise. */
int fx_photo_finish_wanted(void);
/* On the camera's photo task, which waits here while the modules work, one after the other. */
void fx_photo_finished(const FxPhotoFound *found);
/* The tone of the photo is chosen now. can: this shot could be log. 1: develop it as log. */
int fx_photo_developed(uint64_t photo, int can);

/* From the Port. */
uint32_t fx_photo_finish_place(void);        /* 0: the place in the pipeline is there */
uint32_t fx_photo_log_place(void);           /* the same for the tone */
uint32_t fx_photo_ms(void);
int fx_photo_wait(void);                     /* about 1 ms, on the photo task; 0: it cannot wait */
void fx_photo_sync(void *memory, uint64_t bytes);     /* the CPU's cache and what the hardware reads and wrote agree */
#endif
