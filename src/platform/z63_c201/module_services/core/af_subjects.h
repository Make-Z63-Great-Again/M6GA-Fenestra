/* camera.af.subjects v1 (port_subjects.h), the part that is the same on every camera. A Port adds the binding and
 * the functions of the last section, which look at its firmware and change nothing. */
#ifndef FENESTRA_AF_SUBJECTS_H
#define FENESTRA_AF_SUBJECTS_H
#include "fenestra_platform.h"
#include "port_subjects.h"

FxResult fx_subjects_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_subjects_stop(void);

/* From the Port. */
typedef struct {
    uint32_t frame;
    int32_t width, height, pitch;
    const volatile uint8_t *luma;        /* one byte per pixel, readable up to height * pitch; 0: only the size is known */
    uint32_t place;                      /* the Port's own mark of the image */
} FxSubjectsImage;
/* The next subject from *at on, 0: no more. *at is the Port's counter, at first 0. */
int fx_subjects_next(uint32_t *at, Subject *s);
/* Everything of a look but `written`. 0: the camera has no table now. */
int fx_subjects_state(SubjectsLook *l);
/* frame 0: the newest complete image. 0: none, or not there any more. */
int fx_subjects_image(uint32_t frame, FxSubjectsImage *i);
/* Has the camera left the image alone since fx_subjects_image()? */
int fx_subjects_image_same(const FxSubjectsImage *i);
/* The newest image's description; the number of words, at most `room`. */
uint32_t fx_subjects_entry(uint32_t *frame, uint32_t *words, uint32_t room);
#endif
