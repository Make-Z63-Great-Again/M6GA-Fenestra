#include "services.h"
#include "af_firmware.h"
#include "ms_addrs.h"
#include "subject_prefer.h"

enum {
    KIND = 0x188, MODE = 0x190, ID = 0x198, COORDINATES = 0x19c, TRACKING = 0x1b0,
    KIND_AF = 2, DETECTION = 0x148, DETECT_AUTO = 1, DETECT_PEOPLE = 2, BLANK = -1,
    MODE_KEEP = 0, MODE_CANDIDATE = 1, MODE_PLACE = 4, MODE_BEST = 5,
    MODE_SUBJECT = 6, MODE_LAST = 9, MODE_NOBODY = 10
};

const int32_t fx_prefer_ids = AF_SUBJECTS;

uint32_t fx_prefer_place(void) { return fw_route(Z63_PREFER_SITE, Z63_PREFER_STOCK); }
uint64_t fx_prefer_ms(void) { return fw_ticks() / (fw_rate() / 1000u); }

FxPreferSubject fx_prefer_subject(int32_t id) {
    const volatile uint8_t *t = id >= 0 && id < AF_SUBJECTS ? af_subjects(af_pointer(Z63_PREFER_TABLE_ADDR)) : 0;
    if (!t) return (FxPreferSubject){0};
    const volatile uint8_t *e = t + (uint32_t)id * AF_SUBJECT_BYTES;
    const uint32_t role = af_word(e, AF_S_ROLE);
    return (FxPreferSubject){
        .there = af_word(e, AF_S_STATE) == AF_VALID && (int32_t)af_word(e, AF_S_ID) == id,
        .offered = role == AF_ROLE_CHOSEN || (role != AF_ROLE_NONE && !e[AF_S_BLOCKED]),
        .birth = af_birth(e)
    };
}

static uint32_t asked_for(const uint32_t *w) {
    if (w[TRACKING / 4]) return FX_PREFER_BY_USER;
    switch (w[MODE / 4]) {
    case MODE_KEEP:
    case MODE_CANDIDATE:
    case MODE_NOBODY:
        return FX_PREFER_AUTOMATIC;
    case MODE_PLACE:
        return (w[COORDINATES / 4] == (uint32_t)BLANK && w[COORDINATES / 4 + 1] == (uint32_t)BLANK)
            ? FX_PREFER_AUTOMATIC : FX_PREFER_BY_USER;
    default:
        return (w[MODE / 4] == MODE_BEST || w[MODE / 4] > MODE_LAST) ? FX_PREFER_OTHER : FX_PREFER_BY_USER;
    }
}

static uint64_t stock_take(uint32_t *copy) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint64_t (*)(uint32_t *))(uintptr_t)Z63_PREFER_STOCK_TAKE)(copy);
#else
    (void)copy;
    return 0u;
#endif
}

uint64_t fx_z63_prefer_take(uint32_t *copy) {
    const uint64_t done = stock_take(copy);
    if (!fx_prefer_active() || copy[KIND / 4] != KIND_AF) return done;
    const volatile uint8_t *s = fw_view(af_pointer(Z63_PREFER_SETTINGS_ADDR), DETECTION + 4u);
    const uint32_t detection = s ? af_word(s, DETECTION) : 0u;
    FxPreferRequest r = {
        .request = asked_for(copy), .mode = copy[MODE / 4],
        .people = detection == DETECT_AUTO || detection == DETECT_PEOPLE,
        .focusing = FW_AT(uint32_t, Z63_PREFER_SHUTTER_ADDR) || FW_AT(uint32_t, Z63_PREFER_FOCUSING_ADDR),
        .current = FW_AT(uint32_t, AF_CURRENT) == AF_VALID ? FW_AT(int32_t, AF_CURRENT + 4u) : -1
    };
    r.current_birth = r.current >= 0 ? fx_prefer_subject(r.current).birth : 0u;
    const int32_t id = fx_prefer_request(&r);
    if (id >= 0) { copy[ID / 4] = (uint32_t)id; copy[MODE / 4] = MODE_SUBJECT; }
    return done;
}

const FxZ63ModuleService fx_z63_prefer_service = {.call = fx_prefer_call, .stop = fx_prefer_stop};
