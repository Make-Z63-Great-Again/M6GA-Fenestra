#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "port.h"
#include "af_overlay.h"
#include "af_overlay_menu.h"
#include "fenestra_native_menu.h"
#include "fenestra_memory.h"

#undef memset
#undef memcpy
#undef memmove
#undef memcmp
#undef strchr
#undef strcmp

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;
static int host_feature_allowed = 1;
static uint32_t stock_context_calls, stock_context_mode, stock_context_result = 77u;
static uint32_t stock_get_keys[8];
static uint32_t stock_get_count;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memmove(void *dst, const void *src, size_t bytes) { return memmove(dst, src, bytes); }
int fx_memcmp(const void *left, const void *right, size_t bytes) {
    return memcmp(left, right, bytes);
}
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    (void)port;
    return host_feature_allowed &&
           id && strcmp(id, FX_Z63_AF_OVERLAY_FEATURE_ID) == 0;
}
void *fx_card_boot_allocate(void *ctx, uint32_t bytes) {
    (void)ctx;
    return calloc(1u, bytes ? bytes : 1u);
}
void fx_card_boot_release(void *ctx, void *ptr) { (void)ctx; free(ptr); }
uint32_t fx_z63_af_overlay_stock_context(uint32_t focus_mode, void *out) {
    ++stock_context_calls;
    stock_context_mode = focus_mode;
    if (out) *(uint8_t *)out = 0x5au;
    return stock_context_result;
}
uint32_t fx_z63_af_overlay_stock_setting_get(uint32_t key) {
    if (stock_get_count < sizeof(stock_get_keys) / sizeof(stock_get_keys[0]))
        stock_get_keys[stock_get_count++] = key;
    return key == UINT32_C(0x0600056d) ? 1u : 5u;
}

static FxNativePage g_subject_page;
static FxNativeDescriptor g_subject_desc;
static uint8_t g_subject_header[272];
static FxNativeRow g_subject_rows[7];
static uintptr_t g_subject_events[7];
static FxNativeEvent g_subject_template[15];
static uintptr_t g_subject_callbacks[5] = {1u, 1u, 1u, 1u, 1u};

FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id) {
    return group == 2u && (id & 0xffffu) == 0x92u ? &g_subject_page : 0;
}

static void init_subject_page(void) {
    static const uint32_t ids[7] = {
        0x2d7fu, 0x2d80u, 0x2d81u, 0x2e75u, 0x2d82u, 0x2e76u, 0x2d83u,
    };
    static const uint32_t texts[7] = {0x704u, 0x705u, 0x706u, 0x884u, 0x707u, 0x885u, 0x708u};
    memset(&g_subject_page, 0, sizeof(g_subject_page));
    memset(&g_subject_desc, 0, sizeof(g_subject_desc));
    memset(g_subject_rows, 0, sizeof(g_subject_rows));
    memset(g_subject_template, 0, sizeof(g_subject_template));
    for (uint32_t i = 0u; i < 7u; ++i) {
        g_subject_rows[i].word[0] = texts[i];
        g_subject_rows[i].word[2] = 65535u;
        g_subject_rows[i].word[4] = 0x101001u;
        g_subject_rows[i].word[6] = ids[i];
        g_subject_events[i] = (uintptr_t)g_subject_template;
    }
    g_subject_template[0].event = 0x2abu;
    g_subject_template[1].event = 0x2acu;
    g_subject_template[5].event = 0x2b3u;
    g_subject_template[6].event = 0x2b8u;
    g_subject_template[9].event = 0x2ccu;
    g_subject_template[11].event = 0x2dbu;
    g_subject_template[14].event = 0x3f2u;
    g_subject_desc.flags = 0x80001000u;
    g_subject_desc.header = (uintptr_t)g_subject_header;
    g_subject_desc.rows = (uintptr_t)g_subject_rows;
    g_subject_desc.events = (uintptr_t)g_subject_events;
    g_subject_desc.count = 7u;
    g_subject_page.identity = (0x92u << 16) | 2u;
    g_subject_page.descriptor = (uintptr_t)&g_subject_desc;
    g_subject_page.callbacks = (uintptr_t)g_subject_callbacks;
}

static void reset_host(int master_on) {
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 0u;
    fx_z63_item51_init(&host_port.item51);
    if (master_on)
        atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    host_feature_allowed = 1;
    stock_context_calls = 0u;
    stock_context_mode = 0u;
    stock_context_result = 77u;
    stock_get_count = 0u;
    init_subject_page();
}

static void make_valid(afcg_request *request, afcg_profile *profile,
                       afcg_budget budget[AFCG_RAIL_COUNT], afcg_evidence *evidence) {
    memset(request, 0, sizeof(*request));
    memset(profile, 0, sizeof(*profile));
    memset(budget, 0, sizeof(afcg_budget) * AFCG_RAIL_COUNT);
    memset(evidence, 0, sizeof(*evidence));
    request->codec = AFCG_CODEC_STOCK;
    request->readout = AFCG_STOCK_READOUT;
    request->af = AFCG_AF_SINGLE_POINT;
    request->subject_overlay = true;
    request->context_id = 42u;
    request->width = 6048u;
    request->height = 3402u;
    request->fps_num = 30u;
    request->fps_den = 1u;
    request->bit_depth = 10u;
    profile->mode = *request;
    profile->supported = AFCG_YES;
    profile->minimum_thermal = AFCG_THERMAL_WARM;
    for (uint32_t i = 0u; i < AFCG_RAIL_COUNT; ++i) {
        profile->required_bps[i] = 100u;
        budget[i].available = AFCG_YES;
        budget[i].sustainable_bps = 1000u;
        budget[i].reserved_bps = 100u;
    }
    evidence->context_id = request->context_id;
    evidence->fresh = AFCG_YES;
    evidence->subject_overlay_capability = AFCG_YES;
    evidence->thermal = AFCG_THERMAL_COOL;
    for (uint32_t i = 0u; i < AFCG_RAIL_COUNT; ++i)
        evidence->budget[i] = budget[i];
    evidence->profiles = profile;
    evidence->profile_count = 1u;
}

static void test_core_policy(void) {
    afcg_request request;
    afcg_profile profile;
    afcg_budget budget[AFCG_RAIL_COUNT];
    afcg_evidence evidence;
    afcg_state state;
    static const afcg_reason limits[AFCG_RAIL_COUNT] = {
        AFCG_SENSOR_LIMIT, AFCG_ENCODER_LIMIT, AFCG_MEDIA_LIMIT
    };
    make_valid(&request, &profile, budget, &evidence);
    afcg_init(&state);
    assert(afcg_apply(&state, false, &request, &evidence).request_reason == AFCG_OK);
    assert(!state.master_enabled && !state.custom_active);
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_OK);
    assert(state.custom_active && state.effective.af == AFCG_AF_SINGLE_POINT);

    request.af = AFCG_AF_OTHER;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_AF_NOT_SINGLE_POINT);
    assert(state.custom_active);
    afcg_init(&state);
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_AF_NOT_SINGLE_POINT);
    assert(!state.custom_active);

    request.af = AFCG_AF_SINGLE_POINT;
    evidence.subject_overlay_capability = AFCG_UNKNOWN;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_OVERLAY_UNKNOWN);
    evidence.subject_overlay_capability = AFCG_NO;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_OVERLAY_UNSUPPORTED);
    evidence.subject_overlay_capability = AFCG_YES;
    evidence.thermal = AFCG_THERMAL_HOT;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_THERMAL_LIMIT);
    evidence.thermal = AFCG_THERMAL_COOL;
    evidence.budget[1].available = AFCG_NO;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_ENCODER_LIMIT);
    evidence.budget[1].available = AFCG_YES;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_OK);
    evidence.context_id = 43u;
    assert(afcg_refresh(&state, &evidence).fallback_reason == AFCG_EVIDENCE_UNKNOWN);
    assert(!state.custom_active && state.master_enabled);

    /* Exact profile, evidence, capability and budget boundaries stay fail-closed. */
    make_valid(&request, &profile, budget, &evidence);
    afcg_init(&state);
    request.codec = AFCG_H265_OPEN_GATE;
    request.readout = AFCG_STOCK_READOUT;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_MODE_CONFLICT);
    request.readout = AFCG_OPEN_GATE;
    profile.mode = request;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_OK);
    assert(state.custom_active);
    assert(afcg_refresh(&state, NULL).fallback_reason == AFCG_EVIDENCE_UNKNOWN);
    assert(!state.custom_active && state.master_enabled);
    assert(afcg_refresh(&state, &evidence).fallback_reason == AFCG_OK);
    assert(!state.custom_active);

    make_valid(&request, &profile, budget, &evidence);
    request.readout = (afcg_readout)9;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_BAD_MODE);
    request.readout = AFCG_STOCK_READOUT;
    request.af = AFCG_AF_UNSPECIFIED;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_AF_NOT_SINGLE_POINT);
    request.af = AFCG_AF_SINGLE_POINT;
    request.width = 0u;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_BAD_MODE);
    make_valid(&request, &profile, budget, &evidence);
    assert(afcg_apply(&state, true, &request, NULL).request_reason == AFCG_EVIDENCE_UNKNOWN);
    evidence.fresh = AFCG_NO;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_EVIDENCE_UNKNOWN);
    evidence.fresh = AFCG_YES;
    evidence.context_id = 41u;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_EVIDENCE_UNKNOWN);
    evidence.context_id = 42u;
    evidence.subject_overlay_capability = AFCG_NO;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_OVERLAY_UNSUPPORTED);
    evidence.subject_overlay_capability = AFCG_YES;
    evidence.profile_count = 0u;
    evidence.profiles = 0;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_PROFILE_UNKNOWN);
    evidence.profiles = &profile;
    evidence.profile_count = 1u;
    profile.supported = AFCG_NO;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_PROFILE_UNSUPPORTED);
    profile.supported = AFCG_YES;
    profile.mode.width = 6047u;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_PROFILE_UNKNOWN);
    profile.mode.width = request.width;
    afcg_profile duplicate[2] = { profile, profile };
    evidence.profiles = duplicate;
    evidence.profile_count = 2u;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_PROFILE_AMBIGUOUS);
    evidence.profiles = &profile;
    evidence.profile_count = 1u;
    profile.minimum_thermal = AFCG_THERMAL_HOT;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
           AFCG_PROFILE_INVALID);
    profile.minimum_thermal = AFCG_THERMAL_WARM;
    evidence.thermal = AFCG_THERMAL_WARM;
    assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_OK);
    assert(state.custom_active);
    evidence.thermal = AFCG_THERMAL_UNKNOWN;
    assert(afcg_refresh(&state, &evidence).fallback_reason ==
           AFCG_THERMAL_UNKNOWN_REASON);
    assert(!state.custom_active);
    evidence.thermal = AFCG_THERMAL_COOL;
    assert(afcg_refresh(&state, &evidence).fallback_reason == AFCG_OK);
    assert(!state.custom_active);

    for (uint32_t rail = 0u; rail < AFCG_RAIL_COUNT; ++rail) {
        make_valid(&request, &profile, budget, &evidence);
        evidence.budget[rail].available = AFCG_NO;
        assert(afcg_apply(&state, true, &request, &evidence).request_reason == limits[rail]);
        evidence.budget[rail].available = AFCG_UNKNOWN;
        assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
               AFCG_BANDWIDTH_UNKNOWN);
        evidence.budget[rail].available = AFCG_YES;
        evidence.budget[rail].reserved_bps = evidence.budget[rail].sustainable_bps + 1u;
        assert(afcg_apply(&state, true, &request, &evidence).request_reason == limits[rail]);
        evidence.budget[rail].reserved_bps = evidence.budget[rail].sustainable_bps - 99u;
        assert(afcg_apply(&state, true, &request, &evidence).request_reason == limits[rail]);
        evidence.budget[rail].reserved_bps = evidence.budget[rail].sustainable_bps - 100u;
        assert(afcg_apply(&state, true, &request, &evidence).request_reason == AFCG_OK);
        profile.required_bps[rail] = 0u;
        assert(afcg_apply(&state, true, &request, &evidence).request_reason ==
               AFCG_PROFILE_INVALID);
    }

    make_valid(&request, &profile, budget, &evidence);
    request.subject_overlay = false;
    request.af = AFCG_AF_UNSPECIFIED;
    assert(afcg_apply(&state, true, &request, NULL).request_reason == AFCG_OK);
    assert(state.master_enabled && !state.custom_active);
}

static void test_port_policy_and_gate(void) {
    afcg_request request;
    afcg_profile profile;
    afcg_budget budget[AFCG_RAIL_COUNT];
    afcg_evidence evidence;
    make_valid(&request, &profile, budget, &evidence);

    reset_host(0);
    assert(fx_z63_item51_select_af_overlay(&host_port, 1u) == 0);
    assert(fx_z63_af_overlay_select(&host_port, 1u) == 0);
    assert(fx_z63_af_overlay_active(&host_port) == 0);

    reset_host(1);
    assert(fx_z63_item51_select_af_overlay(&host_port, 2u) == 0);
    assert(fx_z63_af_overlay_select(&host_port, 1u) == 1);
    assert(fx_z63_item51_af_overlay(&host_port) == 1u);
    assert(fx_z63_af_overlay_active(&host_port) == 0);
    assert(fx_z63_af_overlay_apply(&host_port, &request, &evidence).request_reason == AFCG_OK);
    assert(fx_z63_af_overlay_active(&host_port) == 1);
    assert(fx_z63_af_overlay_reason(&host_port) == AFCG_OK);

    uint8_t out = 0u;
    assert(fx_z63_af_overlay_gate_context(1u, &out) == 77u);
    assert(out == 0x5au);
    assert(stock_context_calls == 1u && stock_context_mode == 1u);
    assert(stock_get_count == 2u);
    assert(stock_get_keys[0] == UINT32_C(0x0600056d));
    assert(stock_get_keys[1] == UINT32_C(0x0600058d));
    assert(host_port.af_overlay_focus_mode == 1u);
    assert(host_port.af_overlay_af_area == 1u);
    assert(host_port.af_overlay_subject == 5u);
    assert(fx_z63_af_overlay_active(&host_port) == 0);
    assert(fx_z63_af_overlay_reason(&host_port) == AFCG_EVIDENCE_UNKNOWN);

    assert(fx_z63_af_overlay_select(&host_port, 0u) == 1);
    assert(fx_z63_item51_af_overlay(&host_port) == 0u);
    assert(fx_z63_af_overlay_apply(&host_port, &request, &evidence).request_reason == AFCG_OK);
    assert(fx_z63_af_overlay_active(&host_port) == 0);
    assert(fx_z63_af_overlay_select(&host_port, 1u) == 1);
    assert(fx_z63_af_overlay_apply(&host_port, &request, &evidence).request_reason == AFCG_OK);
    assert(fx_z63_af_overlay_active(&host_port) == 1);
    host_feature_allowed = 0;
    assert(fx_z63_af_overlay_allowed(&host_port) == 0);
    assert(fx_z63_af_overlay_active(&host_port) == 0);
    host_feature_allowed = 1;
    assert(fx_z63_af_overlay_active(&host_port) == 1);
    assert(fx_z63_item51_toggle_master(&host_port) == 1);
    assert(fx_z63_item51_master(&host_port.item51) == 0);
    assert(fx_z63_item51_af_overlay(&host_port) == 0u);
    assert(fx_z63_af_overlay_active(&host_port) == 0);

    reset_host(1);
    assert(fx_z63_af_overlay_select(&host_port, 1u) == 1);
    assert(fx_z63_af_overlay_apply(&host_port, &request, &evidence).request_reason == AFCG_OK);
    fx_z63_af_overlay_rollback(&host_port);
    assert(fx_z63_item51_af_overlay(&host_port) == 0u);
    assert(fx_z63_af_overlay_active(&host_port) == 0);
    assert(fx_z63_af_overlay_select(&host_port, 1u) == 1);
    atomic_store_explicit(&host_record.phase, FX_Z63_RECORD_ACTIVE, memory_order_release);
    assert(fx_z63_af_overlay_select(&host_port, 0u) == 0);
    assert(fx_z63_item51_af_overlay(&host_port) == 1u);

    /* NULL port, master-off gate context, movie busy and reason transitions. */
    assert(fx_z63_af_overlay_allowed(0) == 0);
    assert(fx_z63_af_overlay_active(0) == 0);
    assert(fx_z63_af_overlay_reason(0) == AFCG_BAD_ARGUMENT);
    assert(fx_z63_af_overlay_apply(0, &request, &evidence).request_reason ==
           AFCG_BAD_ARGUMENT);
    assert(fx_z63_af_overlay_refresh(0, &evidence).request_reason == AFCG_BAD_ARGUMENT);
    fx_z63_af_overlay_rollback(0);

    reset_host(0);
    assert(fx_z63_af_overlay_gate_context(2u, &out) == 77u);
    assert(out == 0x5au && stock_context_calls == 1u && stock_context_mode == 2u);
    assert(stock_get_count == 0u);
    assert(!host_port.af_overlay_state.master_enabled);

    reset_host(1);
    assert(fx_z63_item51_select_af_overlay(&host_port, 3u) == 0);
    assert(fx_z63_item51_select_af_overlay(&host_port, 1u) == 1);
    fx_test_z63_movie_state = 1u;
    assert(fx_z63_item51_select_af_overlay(&host_port, 0u) == 0);
    assert(fx_z63_af_overlay_select(&host_port, 0u) == 0);
    assert(fx_z63_item51_af_overlay(&host_port) == 1u);
    fx_test_z63_movie_state = 0u;

    assert(fx_z63_af_overlay_apply(&host_port, &request, &evidence).request_reason == AFCG_OK);
    assert(fx_z63_af_overlay_active(&host_port) == 1);
    request.width = 0u;
    assert(fx_z63_af_overlay_apply(&host_port, &request, &evidence).request_reason ==
           AFCG_BAD_MODE);
    assert(fx_z63_af_overlay_reason(&host_port) == AFCG_BAD_MODE);
    assert(fx_z63_af_overlay_active(&host_port) == 1);
    evidence.context_id = 43u;
    assert(fx_z63_af_overlay_refresh(&host_port, &evidence).fallback_reason ==
           AFCG_EVIDENCE_UNKNOWN);
    assert(fx_z63_af_overlay_reason(&host_port) == AFCG_EVIDENCE_UNKNOWN);
    assert(fx_z63_af_overlay_active(&host_port) == 0);
    host_feature_allowed = 0;
    assert(fx_z63_af_overlay_apply(&host_port, &request, &evidence).request_reason == AFCG_OK);
    assert(!host_port.af_overlay_state.master_enabled);
    assert(!host_port.af_overlay_state.custom_active);
    host_feature_allowed = 1;
}

static int u16_eq(const uint16_t *a, const uint16_t *b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

static uint32_t (*find_select_cb(FxNativeMenu *menu, uint32_t row))(void *) {
    for (uint32_t i = 0u; i < FX_NATIVE_EVENTS; ++i) {
        if (((uint32_t)menu->handlers[row][i].event & 0xffffu) == 0x2b3u)
            return (uint32_t (*)(void *))(uintptr_t)menu->handlers[row][i].callback;
    }
    return 0;
}

static void test_menu_projection(void) {
    reset_host(1);
    FxNativePage *stock = &g_subject_page;
    FxNativePage *page = fx_z63_af_overlay_menu_page(&host_port, 0x92u);
    assert(page && page != stock);
    assert(fx_z63_af_overlay_menu_page(&host_port, 0x92u) == page);
    assert(fx_z63_af_overlay_menu_page(&host_port, 0x93u) == 0);
    FxNativeDescriptor *desc = (FxNativeDescriptor *)(uintptr_t)page->descriptor;
    assert(desc && desc->count == 8u);
    FxNativeRow *rows = (FxNativeRow *)(uintptr_t)desc->rows;
    for (uint32_t i = 0u; i < 7u; ++i)
        assert(rows[i].word[6] == g_subject_rows[i].word[6]);
    assert(rows[7].word[0] == FX_Z63_AF_OVERLAY_TEXT_BASE);
    assert(rows[7].word[6] == FX_Z63_AF_OVERLAY_ROW_ID);
    assert((rows[7].word[4] & UINT32_C(0x225d)) == UINT32_C(0x40) &&
           rows[7].word[5] == 0xffffu);
    assert(g_subject_desc.count == 7u);
    const FxNativeEvent *events =
        (const FxNativeEvent *)(uintptr_t)((const uintptr_t *)(uintptr_t)desc->events)[7];
    assert(events[5].next == FX_Z63_AF_OVERLAY_PAGE);
    assert(events[6].next == FX_Z63_AF_OVERLAY_PAGE);
    assert(events[9].next == FX_Z63_AF_OVERLAY_PAGE);
    assert(events[11].next == FX_Z63_AF_OVERLAY_PAGE);
    assert(events[0].event == 0x2abu && events[5].callback != 0u);
    assert(events[6].callback != 0u && events[9].callback != 0u &&
           events[11].callback != 0u);
    assert((events[14].event & 0xffffu) == 0x3f2u);

    FxNativePage *option = fx_z63_af_overlay_menu_page(&host_port, FX_Z63_AF_OVERLAY_PAGE);
    assert(option && (option->identity >> 16) == FX_Z63_AF_OVERLAY_PAGE);
    assert(fx_z63_af_overlay_menu_page(&host_port, FX_Z63_AF_OVERLAY_PAGE) == option);
    FxNativeDescriptor *option_desc = (FxNativeDescriptor *)(uintptr_t)option->descriptor;
    assert(option_desc && option_desc->count == 2u);
    const FxNativeRow *option_rows = (const FxNativeRow *)(uintptr_t)option_desc->rows;
    assert(option_rows[0].word[0] == FX_Z63_AF_OVERLAY_TEXT_BASE + 2u);
    assert(option_rows[0].word[6] == 0x7f89u);
    assert(option_rows[1].word[0] == FX_Z63_AF_OVERLAY_TEXT_BASE + 3u);
    assert(option_rows[1].word[6] == 0x7f8au);
    FxNativeMenu *option_menu = (FxNativeMenu *)option;
    uint32_t (*on_cb)(void *) = find_select_cb(option_menu, 1u);
    uint32_t (*off_cb)(void *) = find_select_cb(option_menu, 0u);
    assert(on_cb && off_cb);
    const uint16_t *text = 0;
    uint32_t bytes = 0u;
    assert(!fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE - 1,
                                        &text, &bytes));
    assert(!fx_z63_af_overlay_menu_text(1, (int32_t)(FX_Z63_AF_OVERLAY_TEXT_BASE +
                                                     FX_Z63_AF_OVERLAY_TEXT_COUNT),
                                        &text, &bytes));
    assert(!fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE, 0, &bytes));
    assert(!fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE, &text, 0));
    assert(fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE + 4u,
                                       &text, &bytes));
    assert(u16_eq(text, u"返回") && bytes == 4u);
    assert(fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE, &text, &bytes));
    assert(u16_eq(text, u"单点 AF 主体叠加: 关闭"));
    assert(on_cb(0) == 1u);
    assert(fx_z63_item51_af_overlay(&host_port) == 1u);
    assert(fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE, &text, &bytes));
    assert(u16_eq(text, u"单点 AF 主体叠加: 开启"));
    assert(fx_z63_af_overlay_menu_text(9, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE, &text, &bytes));
    assert(u16_eq(text, u"單點 AF 主體疊加: 開啟"));
    assert(fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE + 2u,
                                       &text, &bytes));
    assert(u16_eq(text, u"关闭"));
    assert(fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE + 3u,
                                       &text, &bytes));
    assert(u16_eq(text, u"✓ 开启"));
    assert(off_cb(0) == 1u);
    assert(fx_z63_item51_af_overlay(&host_port) == 0u);
    assert(fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE, &text, &bytes));
    assert(u16_eq(text, u"单点 AF 主体叠加: 关闭"));
    assert(fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE + 2u,
                                       &text, &bytes));
    assert(u16_eq(text, u"✓ 关闭"));
    assert(fx_z63_af_overlay_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE + 3u,
                                       &text, &bytes));
    assert(u16_eq(text, u"开启"));

    host_feature_allowed = 0;
    assert(fx_z63_af_overlay_menu_page(&host_port, 0x92u) == 0);
    assert(fx_z63_af_overlay_menu_page(&host_port, FX_Z63_AF_OVERLAY_PAGE) == 0);
    host_feature_allowed = 1;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_af_overlay_menu_page(&host_port, 0x92u) == 0);
    assert(fx_z63_af_overlay_menu_page(&host_port, FX_Z63_AF_OVERLAY_PAGE) == 0);

    /* Stock-page mismatches fail closed instead of projecting a partial copy. */
    reset_host(1);
    g_subject_page.identity = (0x93u << 16) | 2u;
    assert(fx_z63_af_overlay_menu_page(&host_port, 0x92u) == 0);
    reset_host(1);
    g_subject_rows[3].word[6] = 0x2e74u;
    assert(fx_z63_af_overlay_menu_page(&host_port, 0x92u) == 0);
    reset_host(1);
    g_subject_desc.count = 6u;
    assert(fx_z63_af_overlay_menu_page(&host_port, 0x92u) == 0);
    reset_host(1);
    g_subject_events[0] = 0u;
    assert(fx_z63_af_overlay_menu_page(&host_port, 0x92u) == 0);
    reset_host(1);
    g_subject_template[14].event = 0u;
    assert(fx_z63_af_overlay_menu_page(&host_port, 0x92u) == 0);
}

int main(void) {
    test_core_policy();
    test_port_policy_and_gate();
    test_menu_projection();
    return 0;
}
