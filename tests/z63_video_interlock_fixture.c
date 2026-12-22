#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "log_interlock.h"
#include "video_native_menu.h"
#include "z63_feature_catalog.h"
#include "z63_extension_gate.h"

void fx_native_page_initialize(FxNativePage *out, const FxNativePage *parent,
                               uint32_t identity, uintptr_t descriptor,
                               uintptr_t callbacks[5], int child) {
    memset(out, 0, sizeof(*out));
    out->identity = identity;
    out->descriptor = descriptor;
    out->callbacks = (uintptr_t)callbacks;
    out->previous = (uintptr_t)parent;
    (void)child;
}

typedef struct {
    unsigned char slot[Z63_GATE_MAX_FEATURES];
    int in_use[Z63_GATE_MAX_FEATURES];
    int visible[Z63_GATE_MAX_FEATURES];
    int active_rows;
    int visible_rows;
    int arm_calls;
    int rollback_calls;
    int register_calls;
} MockHost;

static int mock_arm(void *ctx, const z63_extension_desc_t *desc) {
    MockHost *m = ctx;
    assert(m && desc && desc->id);
    m->arm_calls++;
    return Z63_GATE_OK;
}

static int mock_rollback(void *ctx, const z63_extension_desc_t *desc) {
    MockHost *m = ctx;
    assert(m && desc && desc->id);
    m->rollback_calls++;
    return Z63_GATE_OK;
}

static int mock_register(void *ctx, const z63_extension_desc_t *desc, void **out_handle) {
    MockHost *m = ctx;
    assert(m && desc && out_handle);
    for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i) {
        if (!m->in_use[i]) {
            m->in_use[i] = 1;
            m->visible[i] = 0;
            m->register_calls++;
            *out_handle = &m->slot[i];
            return Z63_GATE_OK;
        }
    }
    return Z63_GATE_ERR_FULL;
}

static int mock_slot(MockHost *m, void *handle) {
    unsigned char *slot = handle;
    if (!m || !slot) return -1;
    ptrdiff_t index = slot - m->slot;
    return index >= 0 && index < (ptrdiff_t)Z63_GATE_MAX_FEATURES ? (int)index : -1;
}

static int mock_show(void *ctx, void *handle, int visible) {
    MockHost *m = ctx;
    int i = mock_slot(m, handle);
    assert(i >= 0 && m->in_use[i]);
    if (visible && !m->visible[i]) m->visible_rows++;
    if (!visible && m->visible[i]) m->visible_rows--;
    m->visible[i] = visible ? 1 : 0;
    return Z63_GATE_OK;
}

static int mock_unregister(void *ctx, void *handle) {
    MockHost *m = ctx;
    int i = mock_slot(m, handle);
    assert(i >= 0 && m->in_use[i]);
    if (m->visible[i]) m->visible_rows--;
    m->in_use[i] = 0;
    m->visible[i] = 0;
    return Z63_GATE_OK;
}

static int mock_event(void *ctx, void *handle, uint32_t event, uint32_t value) {
    (void)ctx; (void)handle; (void)event; (void)value;
    return Z63_GATE_OK;
}

static int mock_save(void *ctx, int master_on, uint64_t enabled_mask) {
    (void)ctx; (void)master_on; (void)enabled_mask;
    return Z63_GATE_OK;
}

static const z63_extension_desc_t *find_desc(const char *id) {
    size_t count = 0u;
    const z63_extension_desc_t *catalog = z63_feature_catalog(&count);
    for (size_t i = 0u; i < count; ++i)
        if (strcmp(catalog[i].id, id) == 0) return &catalog[i];
    return 0;
}

static void test_catalog_and_default_off_gate(void) {
    const z63_extension_desc_t *prores = find_desc("prores_ctrl");
    const z63_extension_desc_t *log_type = find_desc("item51.log_type");
    const z63_extension_desc_t *view_assist = find_desc("item51.view_assist");
    const z63_extension_desc_t *custom_lut = find_desc("item51.custom_lut");
    const z63_extension_desc_t *r3d = find_desc("r3d_ne");
    const z63_extension_desc_t *color = find_desc("video_color_lut");
    assert(prores && log_type && view_assist && custom_lut && r3d && color);

    assert(prores->id_code == Z63_FEATURE_PRO_RES_CTRL);
    assert(prores->kind == Z63_EXT_KIND_PROVIDER && prores->category == Z63_CATEGORY_VIDEO);
    assert((prores->flags & Z63_EXT_FLAG_UI_ROW) != 0u);
    assert((prores->flags & Z63_EXT_FLAG_HIDDEN) == 0u);
    assert(strcmp(prores->provider, "camera.video.controls") == 0);
    assert(strcmp(prores->native_location, "video.record.quality.prores") == 0);

    assert(log_type->id_code == Z63_FEATURE_LOG_TYPE);
    assert(log_type->kind == Z63_EXT_KIND_PROVIDER && log_type->category == Z63_CATEGORY_VIDEO);
    assert((log_type->flags & Z63_EXT_FLAG_HIDDEN) == 0u);
    assert((log_type->flags & Z63_EXT_FLAG_DEFAULT_OFF) != 0u);
    assert(strcmp(log_type->provider, "camera.video.log_type") == 0);
    assert(strcmp(log_type->native_location, "video.record.log_type") == 0);
    assert((view_assist->flags & Z63_EXT_FLAG_DEFAULT_OFF) != 0u);
    assert((custom_lut->flags & Z63_EXT_FLAG_DEFAULT_OFF) != 0u);

    assert(r3d->id_code == Z63_FEATURE_R3D_NE);
    assert(r3d->kind == Z63_EXT_KIND_PROVIDER && r3d->category == Z63_CATEGORY_VIDEO);
    assert((r3d->flags & Z63_EXT_FLAG_UI_ROW) != 0u);
    assert((r3d->flags & Z63_EXT_FLAG_HIDDEN) == 0u);
    assert((r3d->flags & Z63_EXT_FLAG_DEFAULT_OFF) != 0u);
    assert(strcmp(r3d->provider, "camera.video.r3d_ne") == 0);

    assert(color->id_code == Z63_FEATURE_VIDEO_COLOR_LUT);
    assert(color->kind == Z63_EXT_KIND_PROVIDER && color->category == Z63_CATEGORY_VIDEO);
    assert((color->flags & Z63_EXT_FLAG_UI_ROW) != 0u);
    assert((color->flags & Z63_EXT_FLAG_HIDDEN) == 0u);
    assert((color->flags & Z63_EXT_FLAG_DEFAULT_OFF) != 0u);
    assert(strcmp(color->provider, "camera.video.color") == 0);

    MockHost mock;
    memset(&mock, 0, sizeof(mock));
    const z63_extension_port_ops_t ops = {
        .ctx = &mock,
        .feature_arm = mock_arm,
        .feature_rollback = mock_rollback,
        .menu_register = mock_register,
        .menu_show = mock_show,
        .menu_unregister = mock_unregister,
        .menu_event = mock_event,
        .state_save = mock_save,
        .state_load = 0,
    };
    z63_extension_gate_t gate;
    assert(z63_extension_gate_init(&gate, &ops, 1) == Z63_GATE_OK);
    size_t count = 0u;
    const z63_extension_desc_t *catalog = z63_feature_catalog(&count);
    assert(count == Z63_FEATURE_CATALOG_COUNT);
    for (size_t i = 0u; i < count; ++i)
        assert(z63_extension_gate_register(&gate, &catalog[i]) == (int)i);
    assert(z63_extension_gate_boot(&gate) == Z63_GATE_OK);
    assert(gate.master_on == 1 && mock.visible_rows == 3 && mock.register_calls == 3);
    assert(z63_extension_gate_feature_allowed(&gate, "h265_quality") == 0);
    assert(z63_extension_gate_feature_allowed(&gate, "desqueeze") == 0);

    assert(z63_extension_gate_feature_allowed(&gate, "prores_ctrl") == 1);
    assert(z63_extension_gate_feature_allowed(&gate, "item51.log_type") == 0);
    assert(z63_extension_gate_feature_allowed(&gate, "r3d_ne") == 0);
    assert(z63_extension_gate_feature_allowed(&gate, "video_color_lut") == 0);
    assert(z63_extension_gate_feature_enabled(&gate, Z63_FEATURE_PRO_RES_CTRL) == 1);
    assert(z63_extension_gate_feature_enabled(&gate, Z63_FEATURE_LOG_TYPE) == 0);
    assert(z63_extension_gate_feature_enabled(&gate, Z63_FEATURE_R3D_NE) == 0);
    assert(z63_extension_gate_feature_enabled(&gate, Z63_FEATURE_VIDEO_COLOR_LUT) == 0);

    for (size_t i = 0u; i < count; ++i) {
        if (catalog[i].id_code == Z63_FEATURE_VIDEO_COLOR_LUT) {
            assert(gate.entries[i].registered == 1u);
            assert(gate.entries[i].armed == 0u && gate.entries[i].row_bound == 0u);
            assert(z63_extension_gate_set_feature(&gate, catalog[i].id_code, 1) ==
                   Z63_GATE_OK);
            assert(gate.entries[i].armed == 1u);
            assert(z63_extension_gate_set_feature(&gate, catalog[i].id_code, 0) ==
                   Z63_GATE_OK);
        }
    }
    assert((z63_feature_catalog(NULL)[Z63_FEATURE_SAFE_FORMAT - 1u].flags &
            Z63_EXT_FLAG_DEFAULT_OFF) != 0u);
    assert(!z63_extension_gate_feature_allowed(&gate, "safe_format"));
    assert(z63_extension_gate_set_feature(&gate, Z63_FEATURE_SAFE_FORMAT, 1) == Z63_GATE_OK);
    assert(z63_extension_gate_feature_allowed(&gate, "safe_format"));
    assert(z63_extension_gate_set_feature(&gate, Z63_FEATURE_SAFE_FORMAT, 0) == Z63_GATE_OK);
    assert(z63_extension_gate_set_feature(&gate, Z63_FEATURE_R3D_NE, 1) == Z63_GATE_OK);
    assert(z63_extension_gate_feature_enabled(&gate, Z63_FEATURE_R3D_NE) == 1);
    assert(z63_extension_gate_set_feature(&gate, Z63_FEATURE_R3D_NE, 0) == Z63_GATE_OK);
    assert(gate.last_result == 0);

    int rollbacks = mock.rollback_calls;
    assert(z63_extension_gate_set_feature(&gate, Z63_FEATURE_PRO_RES_CTRL, 0) == Z63_GATE_OK);
    assert(mock.rollback_calls > rollbacks);
    assert(z63_extension_gate_feature_allowed(&gate, "prores_ctrl") == 0);
    assert(z63_extension_gate_feature_enabled(&gate, Z63_FEATURE_PRO_RES_CTRL) == 0);
    assert(z63_extension_gate_set_feature(&gate, Z63_FEATURE_PRO_RES_CTRL, 1) == Z63_GATE_OK);
    assert(z63_extension_gate_feature_allowed(&gate, "prores_ctrl") == 1);

    assert(z63_extension_gate_set_feature(&gate, Z63_FEATURE_LOG_TYPE, 0) == Z63_GATE_OK);
    assert(z63_extension_gate_feature_allowed(&gate, "item51.log_type") == 0);
    assert(z63_extension_gate_set_feature(&gate, Z63_FEATURE_LOG_TYPE, 1) == Z63_GATE_OK);
    assert(z63_extension_gate_feature_allowed(&gate, "item51.log_type") == 1);

    assert(z63_extension_gate_set_master(&gate, 0) == Z63_GATE_OK);
    assert(z63_extension_gate_feature_allowed(&gate, "prores_ctrl") == 0);
    assert(z63_extension_gate_feature_allowed(&gate, "item51.log_type") == 0);
    assert(z63_extension_gate_feature_allowed(&gate, "desqueeze") == 0);
    assert(z63_extension_gate_set_master(&gate, 1) == Z63_GATE_OK);
    assert(z63_extension_gate_feature_allowed(&gate, "prores_ctrl") == 1);
    assert(z63_extension_gate_feature_allowed(&gate, "item51.log_type") == 1);
    assert(z63_extension_gate_feature_allowed(&gate, "r3d_ne") == 0);
    assert(z63_extension_gate_feature_allowed(&gate, "video_color_lut") == 0);
    puts("fixture: video catalog visibility and default-off gate rules");
}

static void test_visible_admit_matrix(void) {
    static const uint32_t parents[] = {
        STOCK_PR_HQ, FILE_EXTRA_ID, FILE_EXTRA_ID + 1u, FILE_EXTRA_ID + 2u, STOCK_HV10,
        FILE_SINGLE_ID, 0x3184u, 0x3185u, 0x30f7u, 0x30f8u, 0x30f9u,
        0x30fau, 0x31bbu, 0x31bcu, 0u, UINT32_MAX,
    };
    assert(video_grade(STOCK_PR_HQ) == 0);
    assert(video_grade(FILE_EXTRA_ID) == 1);
    assert(video_grade(FILE_EXTRA_ID + 1u) == 2);
    assert(video_grade(FILE_EXTRA_ID + 2u) == 3);
    assert(video_grade(STOCK_HV10) == -1);
    assert(video_grade(0x3184u) == -1);

    for (size_t pi = 0u; pi < sizeof(parents) / sizeof(parents[0]); ++pi) {
        uint32_t parent = parents[pi];
        int grade = video_grade(parent);
        for (unsigned row = 0u; row <= 13u; ++row) {
            for (int logs = 0; logs <= 3; ++logs) {
                int visible;
                if (video_raw(parent))
                    visible = parent == STOCK_RAW_A ? (row == 0u || row == 1u)
                                                    : (row == 2u || row == 3u);
                else if (parent == FILE_SINGLE_ID)
                    visible = row == 0u;
                else if (grade >= 0)
                    visible = row == 4u || row == 5u ||
                              ((row == 9u || row == 10u) &&
                               ((uint32_t)logs &
                                (1u << video_row_log(row))));
                else if (parent == STOCK_HV10)
                    visible = (row >= 6u && row <= 8u) ||
                              ((row == 11u || row == 12u) &&
                               ((uint32_t)logs &
                                (1u << video_row_log(row))));
                else
                    visible = 0;
                assert(video_visible(parent, row, logs) == visible);
                assert(video_stock_fallback(parent, row) ==
                       (row < 9u && grade < 0 && parent != STOCK_HV10 &&
                        parent != FILE_SINGLE_ID));
                for (int grades = 0; grades <= 1; ++grades) {
                    int admit = visible && (grades || grade <= 0);
                    for (int busy = 0; busy <= 1; ++busy)
                        assert(video_admit(parent, row, logs, grades, busy) ==
                               (!busy && admit));
                }
            }
            if (row <= 12u) {
                assert(video_row_tone(parent, row) ==
                       (row == 4u || row == 6u ? 0u : row == 7u ? 1u : 2u));
                assert(video_row_log(row) ==
                       (row >= 9u ? 1u + (row - 9u) % 2u : 0u));
            }
        }
    }
    assert(video_row_tone(STOCK_HV10, 11u) ==
           fx_z63_log_expected_tone(FX_Z63_LOG_FILE_H265_10, 1u));
    assert(video_row_tone(STOCK_HV10, 12u) ==
           fx_z63_log_expected_tone(FX_Z63_LOG_FILE_H265_10, 2u));

    static const uint32_t pages[] = {VIDEO_FILE, VIDEO_TONE, 0x118u, 0x10au};
    for (size_t pi = 0u; pi < sizeof(pages) / sizeof(pages[0]); ++pi) {
        uint32_t page = pages[pi];
        for (int master = 0; master <= 1; ++master) {
            for (int ready = 0; ready <= 1; ++ready) {
                for (int fault = 0; fault <= 1; ++fault) {
                    for (int grades = 0; grades <= 1; ++grades) {
                        for (int logs = 0; logs <= 1; ++logs) {
                            for (int r3d = 0; r3d <= 1; ++r3d) {
                                int expected = master && ready && !fault &&
                                    ((page == VIDEO_FILE && (grades || r3d)) ||
                                     (page == VIDEO_TONE &&
                                      (grades || logs || r3d)));
                                assert(video_custom_page(page, master, ready, fault,
                                                         grades, logs, r3d) == expected);
                            }
                        }
                    }
                }
            }
        }
    }
    puts("fixture: video page visibility, stock fallback and admission matrix");
}

static void test_video_page_build(void) {
    struct {
        FxNativeDescriptor d;
        uint64_t tail[2];
    } stock;
    memset(&stock, 0, sizeof(stock));
    FxNativeRow rows[10];
    memset(rows, 0, sizeof(rows));
    FxNativeEvent ev[16];
    memset(ev, 0, sizeof(ev));
    uintptr_t events[10];
    uintptr_t cb[5] = {1u, 2u, 3u, 4u, 5u};
    FxNativePage page;
    memset(&page, 0, sizeof(page));
    page.identity = 0x1160002u;
    page.descriptor = (uintptr_t)&stock.d;
    page.callbacks = (uintptr_t)cb;
    stock.d.rows = (uintptr_t)rows;
    stock.d.events = (uintptr_t)events;
    stock.d.count = 10u;
    static const uint32_t file_ids[10] = {
        0x3184u, 0x3185u, 0x30f7u, STOCK_PR_HQ, 0x30f8u,
        STOCK_HV10, 0x30f9u, 0x31bbu, 0x30fau, 0x31bcu,
    };
    for (uint32_t i = 0u; i < 10u; ++i) {
        rows[i].word[6] = file_ids[i];
        rows[i].word[4] = UINT32_C(0x221d);
        events[i] = (uintptr_t)ev;
    }
    ev[2] = (FxNativeEvent){0x2b0, 0x40590464, 0, 0x712};
    ev[6] = (FxNativeEvent){0x2b8, 0x40590708, 0, 0x713};
    ev[15].event = 0x3f2;

    VideoList files;
    memset(&files, 0, sizeof(files));
    video_build(&files, &page, 100u, 0u, 3303u);
    assert(files.desc.count == 15u);
    assert(files.rows[14].word[6] == FILE_SINGLE_ID2);
    for (unsigned i = 0u; i < 4u; ++i) assert(files.rows[i].word[6] == file_ids[i]);
    for (unsigned i = 0u; i < 3u; ++i) {
        unsigned j = 4u + i;
        assert(files.rows[j].word[6] == FILE_EXTRA_ID + i);
        /* Row text is the Port's native "ProRes 422 / LT / Proxy 10位 (MOV)"
         * bank entry right after the HQ entry: text + 1 .. text + 3. */
        assert(files.rows[j].word[0] == 3303u + 1u + i);
        assert((files.rows[j].word[4] & UINT32_C(0x221d)) == UINT32_C(0x0d));
        assert((files.rows[j].word[4] & UINT32_C(0x2210)) == 0u);
        assert(files.events[j] == (uintptr_t)files.actions);
    }
    /* The built-in HQ row and the three added grades share one action table,
     * so one Port callback covers OK on all four; Nikon's confirm opens the
     * tone page exactly as it does for the stock HQ row. */
    assert(files.events[3] == (uintptr_t)files.actions);
    {
        unsigned confirms = 0u;
        for (unsigned i = 0u; i < 16u; ++i) {
            if (files.actions[i].event == 0x2b8u || files.actions[i].event == 0x2dbu) {
                assert(files.actions[i].callback == 0x403c2c5cu);
                assert(files.actions[i].next == VIDEO_TONE);
                ++confirms;
            }
        }
        assert(confirms == 1u); /* only 0x2b8 is present in this stock table */
    }
    for (unsigned i = 4u; i < 10u; ++i)
        assert(files.rows[i + 3u].word[6] == file_ids[i]);
    assert(files.rows[13].word[6] == FILE_SINGLE_ID);
    assert((files.rows[13].word[4] & UINT32_C(0x221d)) == UINT32_C(0x0d));
    assert(files.events[13] == (uintptr_t)files.actions);
    for (unsigned i = 0u; i < 14u; ++i)
        assert(files.rows[i].word[6] != 7u && files.rows[i].word[6] != 11837u);

    memset(&stock, 0, sizeof(stock));
    memset(rows, 0, sizeof(rows));
    memset(ev, 0, sizeof(ev));
    stock.d.rows = (uintptr_t)rows;
    stock.d.events = (uintptr_t)events;
    stock.d.count = 9u;
    page.identity = 0x1170002u;
    static const uint32_t tone_ids[9] = {
        0x3186u, 0x3187u, 0x3188u, 0x3189u,
        0x30fbu, 0x30fcu, 0x30fdu, 0x30feu, 0x30ffu,
    };
    for (uint32_t i = 0u; i < 9u; ++i) {
        rows[i].word[6] = tone_ids[i];
        rows[i].word[4] = UINT32_C(0x221d);
        events[i] = (uintptr_t)ev;
    }
    ev[5] = (FxNativeEvent){0x2b8, 0x40590fc0, 0, 0x714};
    ev[15].event = 0x3f2;

    VideoList tones;
    memset(&tones, 0, sizeof(tones));
    video_build(&tones, &page, 101u, 102u, 3342u);
    assert(tones.desc.count == 13u);
    assert(tones.rows[9].word[6] == TONE_EXTRA_A);
    assert(tones.rows[10].word[6] == TONE_EXTRA_A + 1u);
    assert(tones.rows[11].word[6] == TONE_EXTRA_B);
    assert(tones.rows[12].word[6] == TONE_EXTRA_B2);
    for (unsigned i = 9u; i < 13u; ++i) {
        assert((tones.rows[i].word[4] & UINT32_C(0x221d)) == 0u);
        assert((tones.rows[i].word[4] & UINT32_C(0x2210)) == 0u);
        assert(tones.events[i] == (uintptr_t)tones.log_events);
    }
    assert(tones.rows[9].word[0] == 3343u && tones.rows[10].word[0] == 3344u);
    assert(tones.rows[11].word[0] == 3343u && tones.rows[12].word[0] == 3344u);
    assert(tones.actions[5].callback == 102u && tones.actions[5].next == 0x714u);
    puts("fixture: 0x116/0x117 copied rows keep codec interlock and guarded R3D row");
}

int main(void) {
    test_catalog_and_default_off_gate();
    test_visible_admit_matrix();
    test_video_page_build();
    return 0;
}
