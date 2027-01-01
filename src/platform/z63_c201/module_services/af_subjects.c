#include "services.h"
#include "af_firmware.h"
#include "ms_addrs.h"
#include "af_subjects.h"
#include <stdatomic.h>

enum {
    ENTRIES = 6, ENTRY = 0x1a0, FRAME = 8, IMAGE = 0xd0, PITCH = 0x28, WIDTH = 0x36,
    HEIGHT = 0x38, PLANE = 0x50, PARTS = 0x848, CLASS = 0x4ac8, PART = 0x2e0,
    PARTS_MAX = 26, REGIONS_MAX = 16, SIDE_MIN = 16, SIDE_MAX = 1024
};

static int32_t half(const volatile uint8_t *p, uint32_t at) {
    return *(const volatile int16_t *)(const volatile void *)(p + at);
}

static const volatile uint8_t *entry(uint32_t i) {
    return fw_view(Z63_AF_RING_ADDR + (uint64_t)i * ENTRY, ENTRY + 8u);
}

static int newest(uint32_t *i) {
    const volatile uint8_t *r = fw_view(Z63_AF_RING_ADDR, 8u);
    /* The stock writer (0x40fdde60, 0x40fddf30..0x40fddf6c) writes entry `cursor`,
     * then stores cursor = (cursor + 1) % 6 and count = min(count + 1, 6). Stock
     * readers (0x40fddf98..0x40fddfbc) start at (cursor + ENTRIES - 1) % ENTRIES. */
    if (!r) return 0;
    const uint32_t count = af_word(r, 0u), cursor = af_word(r, 4u);
    if (!count || count > ENTRIES || cursor >= ENTRIES) return 0;
    *i = (cursor + ENTRIES - 1u) % ENTRIES;
    return 1;
}

static uint64_t seen(uint64_t at) {
    if (at < Z63_AF_DSP_VIEW || at >= Z63_AF_CPU_VIEW) return at;
    const volatile uint8_t *r = fw_view(Z63_AF_REGIONS_ADDR, (REGIONS_MAX + 1u) * 16u);
    for (uint32_t i = 0u; r && i < REGIONS_MAX; ++i)
        if (at < *(const volatile uint64_t *)(const volatile void *)(r + 16u * (i + 1u)))
            return af_word(r, 16u * i + 8u) == 1u ? at - Z63_AF_DSP_VIEW + Z63_AF_CPU_VIEW : at;
    return 0u;
}

static int image_info(uint32_t frame, FxSubjectsImage *o, int pixels) {
    uint32_t i;
    if (!newest(&i)) return 0;
    const uint32_t count = af_word(fw_view(Z63_AF_RING_ADDR, 8u), 0u);
    const volatile uint8_t *e = entry(i);
    for (uint32_t n = 1u; frame && n < count && (!e || af_word(e, FRAME) != frame); ++n)
        e = entry(i = (i + ENTRIES - 1u) % ENTRIES);
    if (!e || !af_word(e, FRAME) || (frame && af_word(e, FRAME) != frame)) return 0;
    const volatile uint8_t *d = e + IMAGE;
    *o = (FxSubjectsImage){
        .frame = af_word(e, FRAME), .place = i,
        .pitch = half(d, PITCH) & 0xffff, .width = half(d, WIDTH), .height = half(d, HEIGHT)
    };
    if (o->width < SIDE_MIN || o->height < SIDE_MIN || o->width > SIDE_MAX ||
        o->height > SIDE_MAX || o->pitch < o->width || o->pitch > 4 * SIDE_MAX)
        return 0;
    if (!pixels) return af_word(e, FRAME) == o->frame;
    const uint64_t at = seen(*(const volatile uint64_t *)(const volatile void *)(d + PLANE));
    const uint64_t bytes = (uint64_t)(uint32_t)(o->pitch * o->height);
    o->luma = fw_view(at, bytes);
    if (o->luma) fw_flush(at, bytes);
    return 1;
}

int fx_subjects_image(uint32_t frame, FxSubjectsImage *o) {
    return image_info(frame, o, 1);
}

int fx_subjects_image_same(const FxSubjectsImage *i) {
    const volatile uint8_t *e = entry(i->place);
    return e && af_word(e, FRAME) == i->frame;
}

uint32_t fx_subjects_entry(uint32_t *frame, uint32_t *words, uint32_t room) {
    uint32_t i;
    const volatile uint8_t *e = newest(&i) ? entry(i) : 0;
    if (!e) return 0u;
    if (room > ENTRY / 4u) room = ENTRY / 4u;
    for (uint32_t k = 0u; k < room; ++k) words[k] = af_word(e, FRAME + 4u * k);
    *frame = af_word(e, FRAME);
    return room;
}

int fx_subjects_state(SubjectsLook *l) {
    const volatile uint8_t *t = af_subjects(af_pointer(Z63_AF_TABLE_ADDR));
    if (!t) return 0;
    FxSubjectsImage image;
    /* A LOOK never reads luma. Only AREA needs to map and flush that plane. */
    if (image_info(0u, &image, 0)) {
        l->frame = image.frame; l->width = image.width; l->height = image.height;
    }
    l->total = af_word(t, AF_COUNT_AT);
    l->af_request = FW_AT(uint32_t, Z63_AF_REQUEST_ADDR + 0x188u);
    l->af_mode = FW_AT(uint32_t, Z63_AF_REQUEST_ADDR + 0x190u);
    l->af_id = FW_AT(uint32_t, AF_CURRENT) == AF_VALID ? FW_AT(int32_t, AF_CURRENT + 4u) : -1;
    l->af_ready = FW_AT(uint8_t, Z63_AF_READY_ADDR);
    return 1;
}

int fx_subjects_next(uint32_t *at, Subject *s) {
    const uint64_t table = af_pointer(Z63_AF_TABLE_ADDR);
    const volatile uint8_t *t = af_subjects(table);
    for (; t && *at < AF_SUBJECTS; ++*at) {
        const volatile uint8_t *e = t + *at * AF_SUBJECT_BYTES;
        if (af_word(e, AF_S_STATE) != AF_VALID) continue;
        s->birth = af_birth(e); s->number = *at; s->id = (int32_t)af_word(e, AF_S_ID);
        s->role = af_word(e, AF_S_ROLE); s->kind = af_word(e, AF_S_KIND); s->blocked = e[AF_S_BLOCKED];
        for (uint32_t c = 0u; c < SUBJECT_CLASSES; ++c) {
            const uint32_t k = e[AF_S_PART + c];
            const volatile uint8_t *p = k < PARTS_MAX
                ? fw_view(table + PARTS + (uint64_t)c * CLASS + (uint64_t)k * PART, PART) : 0;
            if (!p) continue;
            const uint32_t from = af_word(p, 0x2a0u), sized = af_word(p, 0x298u);
            const uint32_t centre = from == 1u ? 0xd0u : from == 2u ? 0x260u : 0x234u;
            const uint32_t size = sized == 1u ? 0xd4u : sized == 2u ? 0x264u : 0x230u;
            s->parts |= 1u << c;
            s->part[c] = (SubjectPart){
                (int16_t)half(p, centre), (int16_t)half(p, centre + 2u),
                (int16_t)half(p, size), (int16_t)half(p, size + 2u), from
            };
        }
        ++*at;
        return 1;
    }
    return 0;
}

/* Serialize admission only. A slow pixel copy must not block LOOK or detach. */
typedef struct { _Atomic uint64_t token, identity; } Reader;
static Reader readers[2];
static atomic_flag readers_lock = ATOMIC_FLAG_INIT;

static void stop_readers(void) {
    for (unsigned i = 0; i < sizeof readers / sizeof *readers; ++i) readers[i].token = 0;
    fx_subjects_stop();
}

static FxResult shared(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                       const FxServiceRequest *q, FxServiceReply *a) {
    if (!owner || !token || (op == FX_RESOURCE_CALL && (!q || !a))) return FX_ARGUMENT;
    const uint64_t id = (uint64_t)owner->owner << 32 | owner->generation;
    const int detach = op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC;
    if (!detach && op != FX_RESOURCE_ATTACH && op != FX_RESOURCE_CALL) return FX_ARGUMENT;
    if (op == FX_RESOURCE_ATTACH && atomic_flag_test_and_set(&readers_lock)) return FX_BUSY;
    Reader *found = 0, *empty = 0;
    for (unsigned i = 0; i < sizeof readers / sizeof *readers; ++i) {
        const uint64_t current = readers[i].token;
        if (current == token) found = &readers[i];
        if (!current) empty = &readers[i];
    }
    if (op == FX_RESOURCE_ATTACH) {
        FxResult rc = FX_OK;
        if (found) rc = found->identity == id ? FX_OK : FX_STALE;
        else if (!empty) rc = FX_BUSY;
        else { empty->identity = id; empty->token = token; }
        atomic_flag_clear(&readers_lock);
        return rc;
    }
    if (!found) return detach ? FX_OK : FX_STALE;
    if (found->identity != id || found->token != token) return FX_STALE;
    if (detach) {
        atomic_compare_exchange_strong(&found->token, &token, 0u);
        return FX_OK;
    }
    return fx_subjects_call(owner, (uint32_t)q->arg[2], q, a);
}

const FxZ63ModuleService fx_z63_subjects_service = {.shared = shared, .stop = stop_readers};
