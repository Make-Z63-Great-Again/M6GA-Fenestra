/* C2.01 group 2. Keep the final 16 descriptor bytes that Nikon stores
 * beyond FxNativeDescriptor. Only unpublished, owned copies are edited. */
#ifndef FX_Z63_VIDEO_NATIVE_MENU_H
#define FX_Z63_VIDEO_NATIVE_MENU_H
#include "fenestra_native_menu.h"

/* Stock 0x116/0x117 extra row IDs (geometry slots, independent of any plugin). */
enum { VIDEO_FILE = 0x116, VIDEO_TONE = 0x117,
       FILE_EXTRA_ID = 11821, TONE_EXTRA_A = 11824,
       TONE_EXTRA_B = 11826, TONE_EXTRA_B2 = 11828,
       STOCK_PR_HQ = 0x31b9, STOCK_HV10 = 0x31ba,
       STOCK_RAW_A = 0x3184, STOCK_RAW_B = 0x3185,
       FILE_SINGLE_ID = 0x31e1, FILE_SINGLE_ID2 = 0x31e2 };
typedef struct {
    FxNativePage page;
    FxNativeDescriptor desc;
    uint64_t tail[2];
    FxNativeRow rows[15];
    uintptr_t events[15], callbacks[5];
    FxNativeEvent actions[16], log_events[16], toggle_events[16], stock[2][16];
} VideoList;

static inline uint32_t video_hash(const void *data, size_t n) {
    const uint8_t *bytes = data;
    uint32_t h = 2166136261u;
    while (n--) h = (h ^ *bytes++) * 16777619u;
    return h;
}

static inline int video_original(const FxNativePage *p, int tone) {
    if (!p || p->identity != (tone ? 0x1170002u : 0x1160002u) ||
        p->descriptor != (tone ? 0xa028cb220ull : 0xa028cb1d0ull) ||
        p->callbacks != (tone ? 0xa028f5978ull : 0xa028f5950ull)) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    return video_hash(d, 80) == (tone ? 0xfc61a60cu : 0xbfed543fu) &&
        video_hash((void *)p->callbacks, 40) == (tone ? 0xfe976fa1u : 0xd9916e92u) &&
        video_hash((void *)d->header, tone ? 476u : 680u) == (tone ? 0x91e1f5a2u : 0x43b39163u) &&
        video_hash((void *)d->rows, tone ? 396u : 440u) == (tone ? 0x75e9b2afu : 0xb346fb8du) &&
        video_hash((void *)d->events, tone ? 72u : 80u) == (tone ? 0x2b6a8a40u : 0xd1ff0e0fu) &&
        video_hash((void *)(uintptr_t)(tone ? 0x43ceca78u : 0x43ceb678u),
                   tone ? 2560u : 5120u) == (tone ? 0x11325341u : 0x26ca2145u);
}

static inline void video_build(VideoList *v, const FxNativePage *p, uintptr_t entry,
                        uintptr_t pick, uint32_t text) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    const uintptr_t *events = (const uintptr_t *)d->events;
    const int tone = d->count == 9u;
    const unsigned donor = tone ? 5u : 3u;
    memcpy(v->callbacks, (void *)p->callbacks, sizeof(v->callbacks));
    v->callbacks[0] = entry;
    fx_native_page_initialize(&v->page, p, p->identity, (uintptr_t)&v->desc, v->callbacks, 0);
    v->desc = *d;
    memcpy(v->tail, d + 1, sizeof(v->tail));
    v->desc.rows = (uintptr_t)v->rows;
    v->desc.events = (uintptr_t)v->events;
    memcpy(v->actions, (void *)events[donor], sizeof(v->actions));
    for (unsigned i = 0; i < 16; i++) {
        FxNativeEvent *e = &v->actions[i];
        if (tone && e->callback == 0x40590fc0u) e->callback = pick;
        /* Nikon's direct-confirm fallback is H.265 8-bit for unknown IDs. */
        if (!tone && (e->event == 0x2b8u || e->event == 0x2dbu)) {
            e->callback = 0x403c2c5cu;
            e->next = VIDEO_TONE;
        }
    }
    memcpy(v->log_events, v->actions, sizeof(v->log_events));
    if (tone) {
        for (unsigned i = 0; i < 16; i++) {
            uint32_t event = (uint32_t)v->log_events[i].event & 0xffffu;
            /* Stock 0x116 maps Right (0x2b3/0x2cc) to submenu and OK (0x2b8/0x2db) to confirm. */
            if (event == 0x2b3u || event == 0x2ccu) {
                v->log_events[i].callback = pick;
                v->log_events[i].condition = 0u;
                v->log_events[i].next = 0x701du; /* MENU2_OWN_PAGE */
            }
        }
    }
    for (unsigned i = 0; i < d->count; i++) {
        unsigned j = !tone && i > donor ? i + 3u : i;
        v->rows[j] = rows[i];
        v->events[j] = (tone ? i >= 4u : i == donor) ? (uintptr_t)v->actions : events[i];
        if (tone && (i == 5u || i == 8u)) {
            v->rows[j].word[4] |= UINT32_C(0x40);
            v->events[j] = (uintptr_t)v->log_events;
        }
    }
    const uint32_t ids[] = {TONE_EXTRA_A, TONE_EXTRA_A + 1u, TONE_EXTRA_B, TONE_EXTRA_B2};
    for (unsigned i = 0; i < (tone ? 4u : 3u); i++) {
        unsigned j = tone ? 9u + i : 4u + i;
        v->rows[j] = rows[tone && i >= 2u ? 8u : donor];
        v->rows[j].word[0] = text + 1u + (tone ? i % 2u : i);
        /* Keep the stock 0x0d right-value slot on the 0x116 file rows; the
         * 0x117 additions stay label-only for now. */
        v->rows[j].word[4] = (v->rows[j].word[4] & ~UINT32_C(0x221d)) |
                             (tone ? UINT32_C(0x40) : UINT32_C(0x0d));
        v->rows[j].word[6] = tone ? ids[i] : FILE_EXTRA_ID + i;
        v->events[j] = tone ? (uintptr_t)v->log_events : (uintptr_t)v->actions;
    }
    if (!tone) {
        unsigned j = 13u;
        v->rows[j] = rows[donor];
        v->rows[j].word[4] = (v->rows[j].word[4] & ~UINT32_C(0x221d)) |
                             UINT32_C(0x0d);
        v->rows[j].word[6] = FILE_SINGLE_ID;
        v->events[j] = (uintptr_t)v->actions;
        memcpy(v->toggle_events, v->actions, sizeof(v->toggle_events));
        v->rows[14u] = rows[donor];
        v->rows[14u].word[4] = (v->rows[14u].word[4] & ~UINT32_C(0x221d)) |
                               UINT32_C(0x0d);
        v->rows[14u].word[6] = FILE_SINGLE_ID2;
        v->events[14u] = (uintptr_t)v->toggle_events;
    }
    v->desc.count = tone ? 13u : 15u;
}

/* All file rows can lead into an added grade. Keep their distinct confirm
 * behaviour while intercepting movement on both sides of the new rows. */
static inline void video_bind_moves(VideoList *v, int tone, uintptr_t move) {
    if (!tone) {
        memcpy(v->stock[0], (void *)v->events[0], sizeof(v->actions));
        memcpy(v->stock[1], (void *)v->events[9], sizeof(v->actions));
        for (unsigned i = 0; i < v->desc.count; ++i)
            if (v->events[i] != (uintptr_t)v->actions &&
                v->events[i] != (uintptr_t)v->toggle_events)
                v->events[i] = (uintptr_t)v->stock[i >= 9u];
    }
    for (unsigned j = 0; j < (tone ? 1u : 4u); ++j) {
        FxNativeEvent *ev = j == 0u ? v->actions
                          : j == 3u ? v->toggle_events
                          : v->stock[j - 1u];
        for (unsigned i = 0; i < 16; ++i) {
            if (ev[i].callback == (tone ? 0x40590d74u : 0x40590464u) ||
                ev[i].callback == (tone ? 0x40590f50u : 0x405904fcu)) ev[i].callback = move;
        }
    }
    if (tone) {
        for (unsigned i = 0; i < 16; ++i) {
            if (v->log_events[i].callback == 0x40590d74u ||
                v->log_events[i].callback == 0x40590f50u)
                v->log_events[i].callback = move;
        }
    }
}

static inline int video_grade(uint32_t id) {
    if (id == STOCK_PR_HQ) return 0;
    if (id >= FILE_EXTRA_ID && id < FILE_EXTRA_ID + 3u)
        return (int)(id - FILE_EXTRA_ID + 1u);
    return -1;
}

/* The custom 0x116/0x117 copies are only served while the master and at
 * least one plugin declared rows for that page. */
static inline int video_custom_page(uint32_t page, int master, int ready, int fault,
                                    int grades, int logs, int single_row) {
    if (!master || !ready || fault || (page != VIDEO_FILE && page != VIDEO_TONE))
        return 0;
    return page == VIDEO_FILE ? (grades != 0 || single_row != 0)
                              : (grades != 0 || logs != 0 || single_row != 0);
}

static inline int video_stock_fallback(uint32_t parent, unsigned row) {
    return row < 9u && video_grade(parent) < 0 && parent != STOCK_HV10 &&
           parent != FILE_SINGLE_ID;
}

static inline uint32_t video_row_tone(uint32_t parent, unsigned row) {
    (void)parent;
    return row == 4u || row == 6u ? 0u : row == 7u ? 1u : 2u;
}

static inline uint32_t video_row_log(unsigned row) {
    return row >= 9u ? 1u + (row - 9u) % 2u : 0u;
}

/* Stock 0x117 exposes only two rows for the two RAW file types. */
static inline int video_raw(uint32_t parent) {
    return parent == STOCK_RAW_A || parent == STOCK_RAW_B;
}

/* Visibility follows plugin-declared bitmasks directly. */
static inline int video_visible(uint32_t parent, unsigned row, int logs) {
    if (parent == FILE_SINGLE_ID)
        return row == 0u;
    if (video_raw(parent))
        return parent == STOCK_RAW_A ? (row == 0u || row == 1u)
                                     : (row == 2u || row == 3u);
    if (video_grade(parent) >= 0)
        return row == 4u || row == 5u ||
               ((row == 9u || row == 10u) &&
                ((uint32_t)logs & (1u << video_row_log(row))));
    return parent == STOCK_HV10 &&
           ((row >= 6u && row <= 8u) ||
            ((row == 11u || row == 12u) &&
             ((uint32_t)logs & (1u << video_row_log(row)))));
}

static inline int video_admit(uint32_t parent, unsigned row, int logs, int grades, int busy) {
    return !busy && video_visible(parent, row, logs) && (grades || video_grade(parent) <= 0);
}
#endif
