#include "af_subjects.h"
#include "fenestra_memory.h"

enum { SIDE_MAX = 4096, STEP_MAX = 8, LINE = 512 };

static FxResult look(FxPlatformOwner *owner, const FxServiceRequest *q, FxServiceReply *a)
{
    SubjectsBuffer b;
    SubjectsLook l;
    if (q->bytes != sizeof(b)) return FX_ARGUMENT;
    memcpy(&b, q->data, sizeof(b));
    if (b.reserved) return FX_ARGUMENT;
    if (b.bytes < sizeof(Subject)) return FX_BOUNDS;
    memset(&l, 0, sizeof(l));
    if (!fx_subjects_state(&l)) return FX_EMPTY;
    const uint32_t room = b.bytes / (uint32_t)sizeof(Subject);
    uint32_t at = 0u;
    Subject s;
    for (l.written = 0u; l.written < room && l.written < SUBJECTS_MAX; ++l.written) {
        memset(&s, 0, sizeof(s));
        if (!fx_subjects_next(&at, &s)) break;
        const FxResult e = fx_platform_module_transfer(owner, b.address + (uint64_t)l.written * sizeof(s), &s, (uint32_t)sizeof(s), 1u);
        if (e != FX_OK) return e;
    }
    memcpy(a->data, &l, sizeof(l));
    a->bytes = (uint32_t)sizeof(l);
    return FX_OK;
}

static FxResult area(FxPlatformOwner *owner, const FxServiceRequest *q, FxServiceReply *a)
{
    SubjectsArea r;
    FxSubjectsImage i;
    static uint8_t line[LINE];                                /* one user, one call at a time */
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (r.reserved || !r.step || r.step > STEP_MAX || r.w <= 0 || r.h <= 0 || r.w > SIDE_MAX || r.h > SIDE_MAX || r.x < 0 || r.y < 0 ||
        r.x > SIDE_MAX || r.y > SIDE_MAX) return FX_ARGUMENT;
    const int32_t step = (int32_t)r.step, columns = r.w / step, lines = r.h / step;
    if (columns * step != r.w || lines * step != r.h) return FX_ARGUMENT;
    if (!fx_subjects_image(r.frame, &i) || !i.luma) return FX_EMPTY;
    if (r.x + r.w > i.width || r.y + r.h > i.height || columns > LINE || (uint32_t)(columns * lines) > r.bytes) return FX_BOUNDS;
    const FxResult range = fx_platform_module_range(owner, r.address, (uint32_t)(columns * lines), 1u);
    if (range != FX_OK) return range;
    for (int32_t y = 0; y < lines; ++y) {
        const volatile uint8_t *from = i.luma + (r.y + y * step) * i.pitch + r.x;
        for (int32_t x = 0; x < columns; ++x) {
            uint32_t sum = 0u;
            for (int32_t v = 0; v < step; ++v)
                for (int32_t u = 0; u < step; ++u) sum += from[v * i.pitch + x * step + u];
            line[x] = (uint8_t)((sum + r.step * r.step / 2u) / (r.step * r.step));
        }
        const FxResult e = fx_platform_module_transfer(owner, r.address + (uint64_t)(uint32_t)(y * columns), line, (uint32_t)columns, 1u);
        if (e != FX_OK) return e;
    }
    const SubjectsImage o = {.frame = i.frame, .width = i.width, .height = i.height, .bytes = (uint32_t)(columns * lines),
                             .torn = fx_subjects_image_same(&i) ? 0u : 1u};
    memcpy(a->data, &o, sizeof(o));
    a->bytes = (uint32_t)sizeof(o);
    return FX_OK;
}

FxResult fx_subjects_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == SUBJECTS_LOOK) return look(owner, q, a);
    if (op == SUBJECTS_AREA) return area(owner, q, a);
    if (op != SUBJECTS_ENTRY || q->bytes) return FX_ARGUMENT;
    SubjectsEntry e;
    memset(&e, 0, sizeof(e));
    e.words = fx_subjects_entry(&e.frame, e.raw, sizeof(e.raw) / sizeof(e.raw[0]));
    if (!e.words) return FX_EMPTY;
    memcpy(a->data, &e, sizeof(e));
    a->bytes = (uint32_t)sizeof(e);
    return FX_OK;
}

void fx_subjects_stop(void) { }
