/* camera.af.prefer v1 (port_subject_prefer.h), the part that is the same on every camera.
 *
 * A Port adds the binding, one place where its autofocus takes a request over, and asks fx_prefer_request() there,
 * and the functions of the last section. */
#ifndef FENESTRA_SUBJECT_PREFER_H
#define FENESTRA_SUBJECT_PREFER_H
#include "fenestra_platform.h"
#include "port_subject_prefer.h"

/* who asks the autofocus for what */
enum { FX_PREFER_AUTOMATIC = 0u,         /* the camera chooses, or keeps what it has */
       FX_PREFER_BY_USER,                /* the user chose a subject or a place, or tracks one */
       FX_PREFER_OTHER };                /* nothing to do with subjects, or not understood */
typedef struct {
    uint32_t request;                    /* FX_PREFER_AUTOMATIC.. */
    uint32_t mode;                       /* the firmware's number, for the status only */
    uint32_t people;                     /* detection is on and may find people */
    uint32_t focusing;                   /* the user keeps the autofocus running now */
    int32_t current;                     /* the subject followed now, -1: none */
    uint64_t current_birth;
} FxPreferRequest;
typedef struct { uint32_t there, offered; uint64_t birth; } FxPreferSubject;    /* offered: the camera itself would take it */

/* Does a module use the service? When not, the Port need not ask. Any task; one load. */
int fx_prefer_active(void);
/* The id to ask for instead of the camera's own choice, or -1: leave the request alone. One task; does not wait. */
int32_t fx_prefer_request(const FxPreferRequest *r);
FxResult fx_prefer_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_prefer_stop(void);

/* From the Port. */
extern const int32_t fx_prefer_ids;                                     /* ids are 0..this - 1 */
uint32_t fx_prefer_place(void);                                         /* PREFER_READY, _TAKEN or _FAILED */
uint64_t fx_prefer_ms(void);
FxPreferSubject fx_prefer_subject(int32_t id);                          /* the autofocus' own view of a subject */
#endif
