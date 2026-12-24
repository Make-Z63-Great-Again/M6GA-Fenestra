/* camera.af.prefer v1 on the Z6III C2.01; the service itself is src/services/subject_prefer.c.
 *
 * One firmware place: the call at 0x410f4010. The autofocus' task takes over the request for a frame there with
 * 0x40db98b8, which copies 0x1b4 bytes from 0xa03ab8a70 to 0xa04b8cd84; from then on it works with the copy only.
 * The camera has a request for "this subject" itself (mode 6, 0x410f4488): it looks the id up with 0x41104980, goes on
 * as without a wish when it finds none, and joins the other modes at 0x410f4b04. Only the mode and the id of the copy
 * are changed, and only for subjects 0x41104980 accepts. */
#include "services.h"
#include "af_firmware.h"
#include "services/subject_prefer.h"

#define COPY UINT64_C(0xa04b8cd84)
#define TABLE UINT64_C(0xa04b88d80)          /* the autofocus' own table of subjects */
#define SETTINGS UINT64_C(0xa03994770)       /* -> the AF settings the requests are made from */
#define SHUTTER UINT64_C(0xa03d8e97c)        /* the release button is held half way */
#define FOCUSING UINT64_C(0xa03d8e9d8)       /* who keeps the autofocus running, one bit each */
enum { KIND = 0x188, MODE = 0x190, ID = 0x198, COORDINATES = 0x19c, TRACKING = 0x1b0, COPY_BYTES = 0x1b4,
       KIND_AF = 2, DETECTION = 0x148, DETECT_AUTO = 1, DETECT_PEOPLE = 2, BLANK = -1 };
/* the request's modes; the others are the user's choices of a subject, a place or a direction */
enum { MODE_KEEP = 0, MODE_CANDIDATE = 1, MODE_PLACE = 4, MODE_BEST = 5, MODE_SUBJECT = 6, MODE_LAST = 9,
       MODE_NOBODY = 10 };   /* 0x40e336b8: no subject and no candidate yet; the autofocus takes the best one, 0x410f462c */

const int32_t fx_prefer_ids = AF_SUBJECTS;
uint32_t fx_prefer_place(void) { return fw_route(UINT64_C(0x410f4010), UINT32_C(0x97f3162a)); }
uint64_t fx_prefer_ms(void) { return fw_ticks() / (fw_rate() / 1000u); }

FxPreferSubject fx_prefer_subject(int32_t id)
{
    const volatile uint8_t *t = id >= 0 && id < AF_SUBJECTS ? af_subjects(af_pointer(TABLE)) : 0;
    if (!t) return (FxPreferSubject){0};
    const volatile uint8_t *e = t + (uint32_t)id * AF_SUBJECT_BYTES;
    /* 0x411024dc takes a subject that is not blocked, or the chosen one. In tables recorded on a camera one subject
     * has role 2, the others the camera offers have 1; those with 0 were too small to have a kind, and are left out. */
    const uint32_t role = af_word(e, AF_S_ROLE);
    return (FxPreferSubject){.there = af_word(e, AF_S_STATE) == AF_VALID && (int32_t)af_word(e, AF_S_ID) == id,
                             .offered = role == AF_ROLE_CHOSEN || (role != AF_ROLE_NONE && !e[AF_S_BLOCKED]), .birth = af_birth(e)};
}

static uint32_t asked_for(const uint32_t *w)
{
    if (w[TRACKING / 4]) return FX_PREFER_BY_USER;
    switch (w[MODE / 4]) {
    case MODE_KEEP: case MODE_CANDIDATE: case MODE_NOBODY: return FX_PREFER_AUTOMATIC;
    case MODE_PLACE: return w[COORDINATES / 4] == (uint32_t)BLANK && w[COORDINATES / 4 + 1] == (uint32_t)BLANK ? FX_PREFER_AUTOMATIC : FX_PREFER_BY_USER;
    default: return w[MODE / 4] == MODE_BEST || w[MODE / 4] > MODE_LAST ? FX_PREFER_OTHER : FX_PREFER_BY_USER;
    }
}

extern uint64_t fx_z63_prefer_stock_take(uint32_t *copy);
/* Runs in the autofocus' task instead of the call that takes the request over. */
uint64_t fx_z63_prefer_take(uint32_t *copy)
{
    const uint64_t done = fx_z63_prefer_stock_take(copy);
    if (!fx_prefer_active() || copy[KIND / 4] != KIND_AF) return done;
    const volatile uint8_t *s = fw_view(af_pointer(SETTINGS), DETECTION + 4u);
    const uint32_t detection = s ? af_word(s, DETECTION) : 0u;
    FxPreferRequest r = {.request = asked_for(copy), .mode = copy[MODE / 4], .people = detection == DETECT_AUTO || detection == DETECT_PEOPLE,
                         .focusing = FW_AT(uint32_t, SHUTTER) || FW_AT(uint32_t, FOCUSING),
                         .current = FW_AT(uint32_t, AF_CURRENT) == AF_VALID ? FW_AT(int32_t, AF_CURRENT + 4u) : -1};
    r.current_birth = r.current >= 0 ? fx_prefer_subject(r.current).birth : 0u;
    const int32_t id = fx_prefer_request(&r);
    if (id >= 0) { copy[ID / 4] = (uint32_t)id; copy[MODE / 4] = MODE_SUBJECT; }
    return done;
}

const FxZ63ModuleService fx_z63_prefer_service = {.call = fx_prefer_call, .stop = fx_prefer_stop};
