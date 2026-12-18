#include "ai_menu.h"
#include "ai_models.h"
#include "port.h"
#include "fenestra_memory.h"
#include "../../card_boot_native.h"

enum {
    AF_KIND_PHOTO = 0,
    AF_KIND_IMENU = 1,
    AF_KIND_VIDEO169 = 2,
    AF_KIND_VIDEO16A = 3,
    AF_KIND_COUNT = 4
};

enum {
    AF_EVENT_BACK = 0x2abu,
    AF_EVENT_SELECT_OK = 0x2b3u,
    AF_EVENT_SELECT_ALT = 0x2b8u,
    AF_EVENT_SELECT_RIGHT = 0x2ccu,
    AF_EVENT_SELECT_MENU = 0x2dbu,
    AF_EVENT_TERMINAL = 0x3f2u,
    AF_STAY = 0x712u,
    AF_BACK_HISTORY = 0x713u
};

typedef struct {
    uint32_t page_id;
    uint32_t kind;
    uint32_t base_count;
    uint32_t direct_handlers;
    uint64_t page_va;
    uint64_t desc_va;
    uint64_t header_va;
    uint64_t rows_va;
    uint64_t events_va;
    uint64_t stock_cb;
} AfPagePin;

static const AfPagePin k_pins[AF_KIND_COUNT] = {
    { 0x92u,  AF_KIND_PHOTO,    7u, 1u,
      UINT64_C(0xa02906210), UINT64_C(0xa028da590),
      UINT64_C(0x43ec97a8), UINT64_C(0x43ec98b8),
      UINT64_C(0x43ec99f0), UINT64_C(0x4061dc30),
    },
    { 0x266u, AF_KIND_IMENU,    7u, 1u,
      UINT64_C(0xa02911190), UINT64_C(0xa028c6130),
      UINT64_C(0x43b785f8), UINT64_C(0x43b78790),
      UINT64_C(0x43b788c8), UINT64_C(0x40539700),
    },
    { 0x169u, AF_KIND_VIDEO169, 2u, 0u,
      UINT64_C(0xa0290b2b0), UINT64_C(0xa028ccbc0),
      UINT64_C(0x43ccf6c0), UINT64_C(0x43ccf7d0),
      UINT64_C(0x43ccf828), UINT64_C(0x4059ced4),
    },
    { 0x16au, AF_KIND_VIDEO16A, 7u, 1u,
      UINT64_C(0xa0290b310), UINT64_C(0xa028ccc10),
      UINT64_C(0x43ccf838), UINT64_C(0x43ccf98c),
      UINT64_C(0x43ccfac0), UINT64_C(0x4059ced4),
    },
};

static const uint32_t k_subject_text[FX_Z63_AI_SUBJECT_ROWS] = {
    1796u, 1797u, 1798u, 2180u, 1799u, 2181u, 1800u
};
static const uint32_t k_photo_row_ids[FX_Z63_AI_SUBJECT_ROWS] = {
    0x2d7fu, 0x2d80u, 0x2d81u, 0x2e75u, 0x2d82u, 0x2e76u, 0x2d83u
};
static const uint32_t k_imenu_row_ids[FX_Z63_AI_SUBJECT_ROWS] = {
    0x355au, 0x355bu, 0x355cu, 0x355du, 0x355eu, 0x355fu, 0x3560u
};
static const uint32_t k_video_row_ids[FX_Z63_AI_SUBJECT_ROWS] = {
    0x3169u, 0x316au, 0x316bu, 0x31e3u, 0x316cu, 0x31e4u, 0x316du
};
static const uint32_t k_video169_text[2] = { 1817u, 1818u };
static const uint32_t k_video169_row_ids[2] = { 0x316fu, 0x3170u };

extern FxNativePage *fx_z63_page_original(uint32_t, uint32_t);
extern FxZ63PortState *fx_z63_port_state(void);

#if !defined(__aarch64__)
extern uint32_t fx_test_z63_ai_stock_subject(uint32_t, uint32_t)
    __attribute__((weak));
#endif

static uint32_t action_handled(void *context)
{
    (void)context;
    return 1u;
}

static uint32_t action_open_model(void *context)
{
    (void)context;
    return 1u;
}

static int subject_slot(uint32_t subject)
{
    return fx_z63_ai_subject_slot(subject);
}

static uint32_t pick_stock(void *context)
{
    (void)context;
    FxZ63PortState *port = fx_z63_port_state();
    int slot = port ? subject_slot(fx_z63_ai_subject(port)) : -1;
    if (port && slot >= 0)
        (void)fx_z63_ai_select_variant(port, (uint32_t)slot,
                                       (uint32_t)Z63_IPU_VARIANT_STOCK);
    return 1u;
}

static uint32_t pick_optimized_or_v2(void *context)
{
    (void)context;
    FxZ63PortState *port = fx_z63_port_state();
    int slot = port ? subject_slot(fx_z63_ai_subject(port)) : -1;
    if (port && slot >= 0) {
        uint32_t variant = slot == (int)Z63_IPU_SLOT_BIRD
                               ? (uint32_t)Z63_IPU_VARIANT_BIRD_V2
                               : (uint32_t)Z63_IPU_VARIANT_OPT;
        (void)fx_z63_ai_select_variant(port, (uint32_t)slot, variant);
    }
    return 1u;
}

static uint32_t pick_bird_v3(void *context)
{
    (void)context;
    FxZ63PortState *port = fx_z63_port_state();
    if (port && fx_z63_port_state() &&
        subject_slot(fx_z63_ai_subject(port)) == (int)Z63_IPU_SLOT_BIRD)
        (void)fx_z63_ai_select_variant(port, (uint32_t)Z63_IPU_SLOT_BIRD,
                                       (uint32_t)Z63_IPU_VARIANT_BIRD_V3);
    return 1u;
}

static uint32_t pick_bird_v3_cal(void *context)
{
    (void)context;
    FxZ63PortState *port = fx_z63_port_state();
    if (port &&
        subject_slot(fx_z63_ai_subject(port)) == (int)Z63_IPU_SLOT_BIRD)
        (void)fx_z63_ai_select_variant(port, (uint32_t)Z63_IPU_SLOT_BIRD,
                                       (uint32_t)Z63_IPU_VARIANT_BIRD_V3_CAL);
    return 1u;
}

static uint32_t pick_bird_v4(void *context)
{
    (void)context;
    FxZ63PortState *port = fx_z63_port_state();
    if (port &&
        subject_slot(fx_z63_ai_subject(port)) == (int)Z63_IPU_SLOT_BIRD)
        (void)fx_z63_ai_select_variant(port, (uint32_t)Z63_IPU_SLOT_BIRD,
                                       (uint32_t)Z63_IPU_VARIANT_BIRD_V4);
    return 1u;
}

#if defined(__aarch64__)
#define AI_SUBJECT_WRAP(fn, cbaddr, page_id, subj) \
    static uint32_t fn(void *context) { \
        uint32_t result = \
            ((uint32_t (*)(void *))(uintptr_t)(cbaddr))(context); \
        FxZ63PortState *port = fx_z63_port_state(); \
        if (port) (void)fx_z63_ai_select_subject(port, (subj)); \
        return result; \
    }
#else
#define AI_SUBJECT_WRAP(fn, cbaddr, page_id, subj) \
    static uint32_t fn(void *context) { \
        (void)(cbaddr); \
        uint32_t result = fx_test_z63_ai_stock_subject \
            ? fx_test_z63_ai_stock_subject((page_id), (subj)) : 1u; \
        (void)context; \
        FxZ63PortState *port = fx_z63_port_state(); \
        if (port) (void)fx_z63_ai_select_subject(port, (subj)); \
        return result; \
    }
#endif

#define AI_DEFINE_WRAPPERS(prefix, cbaddr, page_id) \
    AI_SUBJECT_WRAP(prefix##_0, cbaddr, page_id, FX_Z63_AI_AUTO) \
    AI_SUBJECT_WRAP(prefix##_1, cbaddr, page_id, FX_Z63_AI_PEOPLE) \
    AI_SUBJECT_WRAP(prefix##_2, cbaddr, page_id, FX_Z63_AI_ANIMAL) \
    AI_SUBJECT_WRAP(prefix##_3, cbaddr, page_id, FX_Z63_AI_BIRD) \
    AI_SUBJECT_WRAP(prefix##_4, cbaddr, page_id, FX_Z63_AI_VEHICLE) \
    AI_SUBJECT_WRAP(prefix##_5, cbaddr, page_id, FX_Z63_AI_AIRPLANE) \
    AI_SUBJECT_WRAP(prefix##_6, cbaddr, page_id, FX_Z63_AI_OFF)

AI_DEFINE_WRAPPERS(photo_wrap, UINT64_C(0x4061dc30), 0x92u)
AI_DEFINE_WRAPPERS(imenu_wrap, UINT64_C(0x40539700), 0x266u)
AI_DEFINE_WRAPPERS(video_wrap, UINT64_C(0x4059ced4), 0x16au)

static uintptr_t subject_wrapper(uint32_t kind, uint32_t row)
{
    if (row >= FX_Z63_AI_SUBJECT_ROWS)
        return 0u;
    if (kind == AF_KIND_PHOTO) {
        static const uintptr_t table[FX_Z63_AI_SUBJECT_ROWS] = {
            (uintptr_t)photo_wrap_0, (uintptr_t)photo_wrap_1,
            (uintptr_t)photo_wrap_2, (uintptr_t)photo_wrap_3,
            (uintptr_t)photo_wrap_4, (uintptr_t)photo_wrap_5,
            (uintptr_t)photo_wrap_6
        };
        return table[row];
    }
    if (kind == AF_KIND_IMENU) {
        static const uintptr_t table[FX_Z63_AI_SUBJECT_ROWS] = {
            (uintptr_t)imenu_wrap_0, (uintptr_t)imenu_wrap_1,
            (uintptr_t)imenu_wrap_2, (uintptr_t)imenu_wrap_3,
            (uintptr_t)imenu_wrap_4, (uintptr_t)imenu_wrap_5,
            (uintptr_t)imenu_wrap_6
        };
        return table[row];
    }
    if (kind == AF_KIND_VIDEO16A) {
        static const uintptr_t table[FX_Z63_AI_SUBJECT_ROWS] = {
            (uintptr_t)video_wrap_0, (uintptr_t)video_wrap_1,
            (uintptr_t)video_wrap_2, (uintptr_t)video_wrap_3,
            (uintptr_t)video_wrap_4, (uintptr_t)video_wrap_5,
            (uintptr_t)video_wrap_6
        };
        return table[row];
    }
    return 0u;
}

static int find_terminal(const FxNativeEvent *events, uint32_t *out_count)
{
    if (!events || !out_count)
        return 0;
    for (uint32_t i = 0u; i < FX_Z63_AI_EVENT_MAX; ++i) {
        if (((uint32_t)events[i].event & 0xffffu) == AF_EVENT_TERMINAL) {
            *out_count = i + 1u;
            return 1;
        }
    }
    return 0;
}

static int is_select_event(uint32_t event)
{
    return event == AF_EVENT_SELECT_OK || event == AF_EVENT_SELECT_ALT ||
           event == AF_EVENT_SELECT_RIGHT || event == AF_EVENT_SELECT_MENU;
}

static int stock_page_valid(uint32_t kind, const FxNativePage *stock,
                            const FxNativeDescriptor *desc)
{
    if (!stock || !desc || (uint32_t)kind >= AF_KIND_COUNT)
        return 0;
    const AfPagePin *pin = &k_pins[kind];
    if ((stock->identity & 0xffffu) != 2u ||
        (stock->identity >> 16) != pin->page_id)
        return 0;
    if (!desc->header || !desc->rows || !desc->events ||
        desc->count != pin->base_count)
        return 0;
#if defined(__aarch64__)
    if ((uint64_t)(uintptr_t)stock != pin->page_va ||
        (uint64_t)stock->descriptor != pin->desc_va ||
        (uint64_t)desc->header != pin->header_va ||
        (uint64_t)desc->rows != pin->rows_va ||
        (uint64_t)desc->events != pin->events_va)
        return 0;
#endif
    const FxNativeRow *rows = (const FxNativeRow *)(uintptr_t)desc->rows;
    if (!rows)
        return 0;
    if (kind == AF_KIND_VIDEO169) {
        for (uint32_t i = 0u; i < 2u; ++i) {
            if (rows[i].word[0] != k_video169_text[i] ||
                rows[i].word[6] != k_video169_row_ids[i])
                return 0;
        }
    } else {
        const uint32_t *rids = kind == AF_KIND_PHOTO ? k_photo_row_ids :
                               kind == AF_KIND_IMENU ? k_imenu_row_ids :
                               k_video_row_ids;
        for (uint32_t i = 0u; i < FX_Z63_AI_SUBJECT_ROWS; ++i) {
            if (rows[i].word[0] != k_subject_text[i] ||
                rows[i].word[6] != rids[i])
                return 0;
        }
    }
    return 1;
}

static int copy_stock_handlers(FxNativeEvent out[FX_Z63_AI_EVENT_MAX],
                               const FxNativeEvent *src,
                               uintptr_t stock_cb, uintptr_t wrapper)
{
    uint32_t count = 0u;
    if (!find_terminal(src, &count))
        return 0;
    memcpy(out, src, count * sizeof(FxNativeEvent));
    uint32_t wrapped = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t event = (uint32_t)out[i].event & 0xffffu;
        if (event == AF_EVENT_SELECT_OK || event == AF_EVENT_SELECT_ALT ||
            event == AF_EVENT_SELECT_MENU) {
#if defined(__aarch64__)
            if (out[i].callback != (uint64_t)stock_cb)
                return 0;
#else
            (void)stock_cb;
#endif
            out[i].callback = (uint64_t)wrapper;
            out[i].condition = 0u;
            ++wrapped;
        }
    }
    return wrapped == 3u;
}

static int make_custom_handlers(FxNativeEvent out[FX_Z63_AI_EVENT_MAX],
                                const FxNativeEvent *src, uint32_t src_count,
                                uintptr_t action, uint64_t next,
                                uint64_t back_next)
{
    if (!src || !src_count || src_count > FX_Z63_AI_EVENT_MAX)
        return 0;
    memcpy(out, src, src_count * sizeof(FxNativeEvent));
    int terminal = 0;
    for (uint32_t i = 0u; i < src_count; ++i) {
        uint32_t event = (uint32_t)out[i].event & 0xffffu;
        if (event == AF_EVENT_TERMINAL)
            terminal = 1;
        if (is_select_event(event)) {
            out[i].callback = (uint64_t)action;
            out[i].condition = 0u;
            out[i].next = next;
        } else if (back_next && event == AF_EVENT_BACK) {
            out[i].callback = (uint64_t)action_handled;
            out[i].condition = 0u;
            out[i].next = back_next;
        }
    }
    return terminal;
}

static FxZ63AiStockPage *stock_page_for(FxZ63AiMenu *menu, uint32_t kind)
{
    switch (kind) {
    case AF_KIND_PHOTO:    return &menu->photo;
    case AF_KIND_IMENU:    return &menu->imenu;
    case AF_KIND_VIDEO169: return &menu->video169;
    case AF_KIND_VIDEO16A: return &menu->video16a;
    default:               return 0;
    }
}

static int build_stock_page(FxZ63AiMenu *menu, uint32_t kind)
{
    FxZ63AiStockPage *dst = stock_page_for(menu, kind);
    if (!dst)
        return 0;
    if (dst->built)
        return 1;
    const AfPagePin *pin = &k_pins[kind];
    const FxNativePage *stock = fx_z63_page_original(2u, pin->page_id);
    if (!stock)
        return 0;
    const FxNativeDescriptor *desc =
        (const FxNativeDescriptor *)(uintptr_t)stock->descriptor;
    if (!stock_page_valid(kind, stock, desc))
        return 0;
    const FxNativeRow *stock_rows =
        (const FxNativeRow *)(uintptr_t)desc->rows;
    const uintptr_t *stock_events =
        (const uintptr_t *)(uintptr_t)desc->events;
    if (!stock_rows || !stock_events)
        return 0;

    if (kind == AF_KIND_VIDEO169) {
        if (!build_stock_page(menu, AF_KIND_VIDEO16A))
            return 0;
    }

    memset(dst, 0, sizeof(*dst));
    dst->page = *stock;
    dst->descriptor = *desc;
    dst->base_count = pin->base_count;
    memcpy(dst->rows, stock_rows,
           (size_t)desc->count * sizeof(FxNativeRow));
    memcpy(dst->events, stock_events,
           (size_t)desc->count * sizeof(uintptr_t));

    if (pin->direct_handlers) {
        if (!menu->nav_count) {
            const FxNativeEvent *tpl =
                (const FxNativeEvent *)(uintptr_t)stock_events[1];
            uint32_t tpl_count = 0u;
            if (!tpl || !find_terminal(tpl, &tpl_count))
                return 0;
            memcpy(menu->nav_template, tpl,
                   (size_t)tpl_count * sizeof(FxNativeEvent));
            menu->nav_count = tpl_count;
        }
        for (uint32_t row = 0u; row < pin->base_count; ++row) {
            const FxNativeEvent *src =
                (const FxNativeEvent *)(uintptr_t)stock_events[row];
            uintptr_t wrapper = subject_wrapper(kind, row);
            if (!src || !wrapper ||
                !copy_stock_handlers(dst->handlers[row], src,
                                     (uintptr_t)pin->stock_cb, wrapper))
                return 0;
            dst->events[row] = (uintptr_t)dst->handlers[row];
        }
        if (!menu->donor_ready) {
            menu->row_donor = dst->rows[1];
            menu->donor_ready = 1u;
        }
        uint32_t add = pin->base_count;
        dst->rows[add] = dst->rows[1];
        dst->rows[add].word[0] = FX_Z63_AI_TEXT_ROW;
        dst->rows[add].word[2] = 65535u;
        dst->rows[add].word[4] = (dst->rows[add].word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
        dst->rows[add].word[5] = 0xffffu;
        dst->rows[add].word[6] = FX_Z63_AI_ROW_ID;
        if (!make_custom_handlers(dst->handlers[add], menu->nav_template,
                                  menu->nav_count,
                                  (uintptr_t)action_open_model,
                                  (uint64_t)FX_Z63_AI_MODEL_PAGE, 0u))
            return 0;
        dst->events[add] = (uintptr_t)dst->handlers[add];
    } else {
        uint32_t add = pin->base_count;
        FxZ63AiStockPage *video = &menu->video16a;
        uint32_t tpl_count = 0u;
        if (!video->built || !find_terminal(video->handlers[1], &tpl_count))
            return 0;
        dst->rows[add] = dst->rows[0];
        dst->rows[add].word[0] = FX_Z63_AI_TEXT_ROW;
        dst->rows[add].word[2] = 65535u;
        dst->rows[add].word[4] = (dst->rows[add].word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
        dst->rows[add].word[5] = 0xffffu;
        dst->rows[add].word[6] = FX_Z63_AI_ROW_ID;
        if (!make_custom_handlers(dst->handlers[add], video->handlers[1],
                                  tpl_count,
                                  (uintptr_t)action_open_model,
                                  (uint64_t)FX_Z63_AI_MODEL_PAGE, 0u))
            return 0;
        dst->events[add] = (uintptr_t)dst->handlers[add];
    }

    dst->descriptor.rows = (uintptr_t)dst->rows;
    dst->descriptor.events = (uintptr_t)dst->events;
    dst->descriptor.count = (uint16_t)(pin->base_count + 1u);
    dst->page.descriptor = (uintptr_t)&dst->descriptor;
    dst->built = 1u;
    return 1;
}

static int model_refresh(FxZ63AiMenu *menu)
{
    if (!build_stock_page(menu, AF_KIND_PHOTO) || !menu->donor_ready ||
        !menu->nav_count)
        return 0;
    FxZ63AiStockPage *base = &menu->photo;
    FxZ63AiModelPage *dst = &menu->model;
    uint32_t subject = fx_z63_ai_subject(menu->owner);
    int slot = subject_slot(subject);

    uint32_t text[FX_Z63_AI_ROWS_MAX];
    uintptr_t action[FX_Z63_AI_ROWS_MAX];
    uint32_t count = 0u;
    text[count] = FX_Z63_AI_TEXT_STOCK;
    action[count++] = (uintptr_t)pick_stock;
    if (slot == (int)Z63_IPU_SLOT_BIRD) {
        text[count] = FX_Z63_AI_TEXT_BIRD_V2;
        action[count++] = (uintptr_t)pick_optimized_or_v2;
        text[count] = FX_Z63_AI_TEXT_BIRD_V3;
        action[count++] = (uintptr_t)pick_bird_v3;
        text[count] = FX_Z63_AI_TEXT_BIRD_V3_CAL;
        action[count++] = (uintptr_t)pick_bird_v3_cal;
        text[count] = FX_Z63_AI_TEXT_BIRD_V4;
        action[count++] = (uintptr_t)pick_bird_v4;
    } else if (slot >= 0) {
        text[count] = FX_Z63_AI_TEXT_OPT;
        action[count++] = (uintptr_t)pick_optimized_or_v2;
    }
    uint32_t back_row = count;
    text[count] = FX_Z63_AI_TEXT_BACK;
    action[count++] = (uintptr_t)action_handled;

    memset(dst->rows, 0, sizeof(dst->rows));
    memset(dst->events, 0, sizeof(dst->events));
    for (uint32_t i = 0u; i < count; ++i) {
        dst->rows[i] = menu->row_donor;
        dst->rows[i].word[0] = text[i];
        dst->rows[i].word[2] = 65535u;
        dst->rows[i].word[4] = (dst->rows[i].word[4] & ~UINT32_C(0x225d)) | UINT32_C(0);
        dst->rows[i].word[5] = 0xffffu;
        dst->rows[i].word[6] = FX_Z63_AI_ROW_BASE + i;
        uint64_t next = i == back_row ? (uint64_t)AF_BACK_HISTORY
                                      : (uint64_t)AF_STAY;
        if (!make_custom_handlers(dst->handlers[i], menu->nav_template,
                                  menu->nav_count, action[i], next,
                                  (uint64_t)AF_BACK_HISTORY))
            return 0;
        dst->events[i] = (uintptr_t)dst->handlers[i];
    }

    const uint8_t *hdr_src =
        (const uint8_t *)(uintptr_t)base->descriptor.header;
    if (!hdr_src)
        return 0;
    memcpy(dst->header, hdr_src, 272u);
    uint32_t title = FX_Z63_AI_TEXT_TITLE;
    memcpy(dst->header + 68u, &title, sizeof(title));

    dst->descriptor = base->descriptor;
    dst->descriptor.header = (uintptr_t)dst->header;
    dst->descriptor.rows = (uintptr_t)dst->rows;
    dst->descriptor.events = (uintptr_t)dst->events;
    dst->descriptor.count = (uint16_t)count;

    for (uint32_t i = 0u; i < 5u; ++i)
        dst->callbacks[i] = (uintptr_t)action_handled;
#if defined(__aarch64__)
    dst->callbacks[2] = (uintptr_t)UINT64_C(0x403c32c8);
#endif
    FxNativePage source = base->page;
    source.callbacks = 0u;
    memset(&dst->page, 0, sizeof(dst->page));
    uint32_t identity = (FX_Z63_AI_MODEL_PAGE << 16) |
                        (base->page.identity & 0xffffu);
    fx_native_page_initialize(&dst->page, &source, identity,
                              (uintptr_t)&dst->descriptor, dst->callbacks, 0);
    dst->built = 1u;
    return 1;
}

FxNativePage *fx_z63_ai_menu_page(FxZ63AiMenu **slot,
                                  FxZ63PortState *owner,
                                  uint32_t page_id)
{
    if (!slot || !owner || !fx_z63_ai_allowed(owner))
        return 0;
    uint32_t kind = AF_KIND_COUNT;
    if (page_id == 0x92u)
        kind = AF_KIND_PHOTO;
    else if (page_id == 0x266u)
        kind = AF_KIND_IMENU;
    else if (page_id == 0x169u)
        kind = AF_KIND_VIDEO169;
    else if (page_id == 0x16au)
        kind = AF_KIND_VIDEO16A;
    else if (page_id != FX_Z63_AI_MODEL_PAGE)
        return 0;

    if (!*slot) {
        FxZ63AiMenu *menu =
            (FxZ63AiMenu *)fx_card_boot_allocate(0, (uint32_t)sizeof(*menu));
        if (!menu)
            return 0;
        memset(menu, 0, sizeof(*menu));
        menu->owner = owner;
        *slot = menu;
    }
    FxZ63AiMenu *menu = *slot;
    if (page_id == FX_Z63_AI_MODEL_PAGE) {
        if (!model_refresh(menu))
            return 0;
        return &menu->model.page;
    }
    if (!build_stock_page(menu, kind))
        return 0;
    return &stock_page_for(menu, kind)->page;
}
