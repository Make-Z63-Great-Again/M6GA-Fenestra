#include "af_overlay_menu.h"
#include "af_overlay.h"
#include "fenestra_gate.h"
#include "port.h"
#include "fenestra_memory.h"
#include "../../card_boot_native.h"

enum {
    AF_SUBJECT_PAGE = 0x92u,
    AF_SUBJECT_STOCK_ROWS = 7u,
    AF_SUBJECT_ROWS = 8u,
    AF_EVENT_TERMINAL = 0x3f2u,
    AF_EVENT_BACK = 0x2abu,
    AF_STAY = 0x712u,
    AF_BACK_HISTORY = 0x713u,
};

#define AF_SUBJECT_PAGE_ADDRESS UINT64_C(0xa02906210)
#define AF_SUBJECT_DESCRIPTOR UINT64_C(0xa028da590)
#define AF_SUBJECT_HEADER UINT64_C(0x43ec97a8)
#define AF_SUBJECT_ROWS_ADDRESS UINT64_C(0x43ec98b8)
#define AF_SUBJECT_EVENTS_ADDRESS UINT64_C(0x43ec99f0)
#define AF_SUBJECT_CALLBACKS UINT64_C(0xa028f45a0)

typedef struct FxZ63AfOverlayMenu {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[AF_SUBJECT_ROWS];
    uintptr_t events[AF_SUBJECT_ROWS];
    FxNativeEvent handlers[FX_NATIVE_EVENTS];
    FxNativeEvent navigation[FX_NATIVE_EVENTS];
    FxNativeMenu option_menu;
    uint32_t built;
} FxZ63AfOverlayMenu;

extern FxNativePage *fx_z63_page_original(uint32_t, uint32_t);
extern FxZ63PortState *fx_z63_port_state(void);

static uint32_t handled(void *context)
{
    (void)context;
    return 1u;
}

#define AF_OVERLAY_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63PortState *port = fx_z63_port_state(); \
        if (port) (void)fx_z63_af_overlay_select(port, (value)); \
        return 1u; \
    }

AF_OVERLAY_CHOICE(select_overlay_off, 0u)
AF_OVERLAY_CHOICE(select_overlay_on, 1u)

static int subject_stock_valid(const FxNativePage *page)
{
    static const uint32_t row_ids[AF_SUBJECT_STOCK_ROWS] = {
        0x2d7fu, 0x2d80u, 0x2d81u, 0x2e75u, 0x2d82u, 0x2e76u, 0x2d83u,
    };
    if (!page || (page->identity >> 16) != AF_SUBJECT_PAGE)
        return 0;
    const FxNativeDescriptor *desc =
        (const FxNativeDescriptor *)(uintptr_t)page->descriptor;
    if (!desc || desc->count != AF_SUBJECT_STOCK_ROWS ||
        !desc->header || !desc->rows || !desc->events || !page->callbacks)
        return 0;
#if defined(__aarch64__)
    if ((uintptr_t)page != AF_SUBJECT_PAGE_ADDRESS ||
        page->descriptor != AF_SUBJECT_DESCRIPTOR ||
        page->callbacks != AF_SUBJECT_CALLBACKS ||
        desc->flags != UINT32_C(0x80001000) ||
        desc->header != AF_SUBJECT_HEADER ||
        desc->rows != AF_SUBJECT_ROWS_ADDRESS ||
        desc->events != AF_SUBJECT_EVENTS_ADDRESS)
        return 0;
#endif
    const FxNativeRow *rows = (const FxNativeRow *)(uintptr_t)desc->rows;
    for (uint32_t i = 0u; i < AF_SUBJECT_STOCK_ROWS; ++i) {
        if (rows[i].word[6] != row_ids[i])
            return 0;
    }
    const uintptr_t *events = (const uintptr_t *)(uintptr_t)desc->events;
    return events[0] != 0u;
}

static FxZ63AfOverlayMenu *overlay_menu(FxZ63PortState *owner)
{
    if (!owner)
        return 0;
    if (owner->af_overlay_menu)
        return (FxZ63AfOverlayMenu *)owner->af_overlay_menu;
    FxZ63AfOverlayMenu *state =
        fx_card_boot_allocate(0, (uint32_t)sizeof(*state));
    if (!state)
        return 0;
    memset(state, 0, sizeof(*state));
    owner->af_overlay_menu = state;
    return state;
}

static int build_overlay_menu(FxZ63PortState *owner, FxZ63AfOverlayMenu *state)
{
    if (!owner || !state)
        return 0;
    if (state->built)
        return 1;
    const FxNativePage *stock = fx_z63_page_original(2u, AF_SUBJECT_PAGE);
    if (!subject_stock_valid(stock))
        return 0;
    const FxNativeDescriptor *desc =
        (const FxNativeDescriptor *)(uintptr_t)stock->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)(uintptr_t)desc->rows;
    const uintptr_t *events = (const uintptr_t *)(uintptr_t)desc->events;
    const FxNativeEvent *template =
        (const FxNativeEvent *)(uintptr_t)events[0];
    uint32_t nav_count = 0u;
    for (; nav_count < FX_NATIVE_EVENTS; ++nav_count) {
        if (((uint32_t)template[nav_count].event & 0xffffu) == AF_EVENT_TERMINAL)
            break;
    }
    if (nav_count >= FX_NATIVE_EVENTS)
        return 0;
    ++nav_count;

    state->page = *stock;
    state->descriptor = *desc;
    memcpy(state->rows, rows, AF_SUBJECT_STOCK_ROWS * sizeof(state->rows[0]));
    memcpy(state->events, events, AF_SUBJECT_STOCK_ROWS * sizeof(state->events[0]));
    memcpy(state->navigation, template, nav_count * sizeof(state->navigation[0]));

    FxNativeRow *row = &state->rows[AF_SUBJECT_STOCK_ROWS];
    *row = state->rows[1];
    row->word[0] = FX_Z63_AF_OVERLAY_TEXT_BASE;
    row->word[2] = 65535u;
    row->word[4] = (row->word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
    row->word[5] = 0xffffu;
    row->word[6] = FX_Z63_AF_OVERLAY_ROW_ID;
    const uint32_t select_events[4] = {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu};
    if (fx_native_menu_link(state->handlers, state->navigation,
                            AF_EVENT_TERMINAL, select_events,
                            (uintptr_t)handled,
                            (uint64_t)FX_Z63_AF_OVERLAY_PAGE) != FX_OK)
        return 0;
    state->events[AF_SUBJECT_STOCK_ROWS] = (uintptr_t)state->handlers;
    state->descriptor.rows = (uintptr_t)state->rows;
    state->descriptor.events = (uintptr_t)state->events;
    state->descriptor.count = (uint16_t)AF_SUBJECT_ROWS;
    state->page.descriptor = (uintptr_t)&state->descriptor;

    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled,
        UINT64_C(0x403c32c8),
        (uintptr_t)handled, (uintptr_t)handled,
    };
    const FxNativeMenuProfile profile = {
        &state->page, &state->rows[1], state->navigation,
        AF_EVENT_TERMINAL, AF_EVENT_BACK,
        {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu}, AF_STAY, AF_BACK_HISTORY,
    };
    const FxNativeEntry entries[] = {
        {FX_Z63_AF_OVERLAY_TEXT_BASE + 2u, 0x7f89u, 0u, 0u,
         (uintptr_t)select_overlay_off, AF_STAY},
        {FX_Z63_AF_OVERLAY_TEXT_BASE + 3u, 0x7f8au, 0u, 0u,
         (uintptr_t)select_overlay_on, AF_STAY},
        {FX_Z63_AF_OVERLAY_TEXT_BASE + 4u, 0x7f8fu, 0u, 0u,
         (uintptr_t)handled, AF_BACK_HISTORY},
    };
    if (fx_native_menu_build(&state->option_menu, &profile,
                             FX_Z63_AF_OVERLAY_PAGE,
                             FX_Z63_AF_OVERLAY_TEXT_BASE + 1u,
                             entries,
                             (uint32_t)(sizeof(entries) / sizeof(*entries)),
                             callbacks) != FX_OK)
        return 0;
    state->built = 1u;
    return 1;
}

FxNativePage *fx_z63_af_overlay_menu_page(FxZ63PortState *owner, uint32_t page_id)
{
    if (!owner || !fx_z63_af_overlay_allowed(owner))
        return 0;
    if (page_id != AF_SUBJECT_PAGE && page_id != FX_Z63_AF_OVERLAY_PAGE)
        return 0;
    FxZ63AfOverlayMenu *state = overlay_menu(owner);
    if (!state || !build_overlay_menu(owner, state))
        return 0;
    return page_id == AF_SUBJECT_PAGE ? &state->page : &state->option_menu.page;
}

int fx_z63_af_overlay_menu_text(int32_t language, int32_t id,
                                const uint16_t **text, uint32_t *bytes)
{
    static const uint16_t row[2][2][28] = {
        {u"单点 AF 主体叠加: 关闭", u"单点 AF 主体叠加: 开启"},
        {u"單點 AF 主體疊加: 關閉", u"單點 AF 主體疊加: 開啟"},
    };
    static const uint16_t title[2][16] = {
        u"单点 AF 主体叠加", u"單點 AF 主體疊加",
    };
    static const uint16_t choice[2][2][2][12] = {
        {{u"✓ 关闭", u"关闭"}, {u"✓ 开启", u"开启"}},
        {{u"✓ 關閉", u"關閉"}, {u"✓ 開啟", u"開啟"}},
    };
    static const uint16_t back[2][4] = {u"返回", u"返回"};
    if (!text || !bytes || id < (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE ||
        id >= (int32_t)(FX_Z63_AF_OVERLAY_TEXT_BASE + FX_Z63_AF_OVERLAY_TEXT_COUNT))
        return 0;
    const uint32_t li = language == 9 ? 1u : 0u;
    const uint32_t index = (uint32_t)id - FX_Z63_AF_OVERLAY_TEXT_BASE;
    const FxZ63PortState *port = fx_z63_port_state();
    const uint32_t on = fx_z63_item51_af_overlay(port) != 0u ? 1u : 0u;
    switch (index) {
    case 0u:
        *text = row[li][on];
        break;
    case 1u:
        *text = title[li];
        break;
    case 2u:
        *text = choice[li][0u][on ? 1u : 0u];
        break;
    case 3u:
        *text = choice[li][1u][on ? 0u : 1u];
        break;
    default:
        *text = back[li];
        break;
    }
    uint32_t length = 0u;
    while ((*text)[length])
        ++length;
    *bytes = length * (uint32_t)sizeof(uint16_t);
    return 1;
}
