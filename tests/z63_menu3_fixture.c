#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "menu3_registry.h"
#include "video_native_pages_addrs.h"

static int grade_result = 1;
static uint32_t last_grade;
int fx_z63_video_menu_grade(uint32_t owner, uint32_t generation, uint32_t grade) {
    assert(owner == 0x202u && generation == 1u);
    last_grade = grade;
    return grade_result;
}
int fx_z63_video_menu_nraw(uint32_t owner, uint32_t generation, uint32_t pick) {
    (void)owner; (void)generation; (void)pick;
    assert(0 && "Unrelated mutex reached the N-RAW callback");
    return 0;
}

static FxZ63Menu3Facts g_facts;
static uint32_t g_gate_mask;

static uint32_t reads;
static int available = 1;
static int fake_facts(FxZ63Menu3Facts *out, uint32_t requested) {
    reads |= requested;
    *out = g_facts;
    return available;
}
static int fake_gate(uint32_t code) { return code < 32u ? (int)((g_gate_mask >> code) & 1u) : -1; }

static FxResult call_m3(uint64_t tok, uint32_t op, const void *data, uint32_t bytes,
                        FxServiceReply *rep) {
    FxPlatformOwner own = {.owner = (uint32_t)(tok & 0xffffffffu), .generation = 1u};
    FxServiceRequest req;
    memset(&req, 0, sizeof(req));
    req.bytes = bytes;
    if (data && bytes) memcpy(req.data, data, bytes);
    memset(rep, 0, sizeof(*rep));
    return fx_z63_menu3_call(&own, tok, op, &req, rep);
}

static void check_condition(uint64_t token, FxZ63Menu3Cond c, uint32_t valid, uint32_t matched) {
    FxServiceReply rep;
    FxZ63Menu3ConditionInfo info;
    assert(call_m3(token, FX_Z63_MENU3_QUERY_CONDITION, &c, sizeof(c), &rep) == FX_OK);
    assert(rep.bytes == sizeof(info));
    memcpy(&info, rep.data, sizeof(info));
    assert(info.size == sizeof(info) && info.version == 3u);
    assert(info.valid == valid && info.matched == matched);
}

static void check_fixed_targets(uint64_t token) {
    FxServiceReply rep;
    FxZ63Menu3TargetInfo info;
    FxZ63Menu3TargetQuery q = {sizeof(q), FX_Z63_MENU3_VERSION, FX_Z63_M3_NATIVE_PAGE, 2u, 0x116u, 0u};
    assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &q, sizeof(q), &rep) == FX_OK);
    assert(rep.bytes == sizeof(info));
    memcpy(&info, rep.data, sizeof(info));
    assert(info.size == sizeof(info) && info.version == 3u && info.evidence == FX_Z63_M3_EVIDENCE_FIXED);
    assert(info.ops_mask == (FX_Z63_M3_CAP_PAGE_HOOK | FX_Z63_M3_CAP_MUTEX_OPTION));
    q.row_or_slot = 11821u;
    assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &q, sizeof(q), &rep) == FX_ARGUMENT && !rep.bytes);
    q.scope = FX_Z63_M3_NATIVE_ROW;
    assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &q, sizeof(q), &rep) == FX_OK);
    memcpy(&info, rep.data, sizeof(info));
    assert(info.ops_mask == (FX_Z63_M3_CAP_MUTEX_OPTION | FX_Z63_M3_CAP_ROW_STATE));
    q.page_id = 0x117u;
    assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &q, sizeof(q), &rep) == FX_OK);
    memcpy(&info, rep.data, sizeof(info));
    assert(!info.ops_mask && !info.evidence);
    q.page_id = 0x7011u;
    assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &q, sizeof(q), &rep) == FX_ARGUMENT);
    q = (FxZ63Menu3TargetQuery){sizeof(q), 3u, FX_Z63_M3_IMENU_PAGE, 0u, FX_Z63_M3_IMENU_VIDEO, 0u};
    assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &q, sizeof(q), &rep) == FX_OK);
    memcpy(&info, rep.data, sizeof(info));
    assert(info.ops_mask == FX_Z63_M3_CAP_IMENU_BIND);
    q.scope = FX_Z63_M3_IMENU_SLOT;
    for (q.page_id = 1u; q.page_id <= 3u; ++q.page_id) {
        for (q.row_or_slot = 0u; q.row_or_slot <= 25u; ++q.row_or_slot) {
            assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &q, sizeof(q), &rep) == FX_OK);
            memcpy(&info, rep.data, sizeof(info));
            int wired = q.page_id == FX_Z63_M3_IMENU_VIDEO && q.row_or_slot >= 17u && q.row_or_slot <= 24u;
            assert(info.ops_mask == (wired ? FX_Z63_M3_CAP_IMENU_BIND : 0u));
            assert(info.evidence == (wired ? FX_Z63_M3_EVIDENCE_FIXED : 0u));
        }
    }
    q.version = 4u;
    assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &q, sizeof(q), &rep) == FX_ARGUMENT && !rep.bytes);
    assert(call_m3(token, FX_Z63_MENU3_QUERY_TARGET, &q, sizeof(q) - 1u, &rep) == FX_ARGUMENT && !rep.bytes);
}

static int confirm_grade(uint32_t owner, uint32_t generation, uint32_t grade, const void *ticket) {
    assert(owner == 1u && generation == 1u && grade == 1u && ticket);
    return 2; /* FX_VIDEO_MENU_COMMITTED */
}

/* A writer can complete after another task has begun a registry transaction.
 * Both commit and rollback must agree with the resulting live registration. */
static void grade_batch(void) {
    const uint64_t owner = 1u, other = 2u;
    FxZ63Menu3Mutex row = {
        .size = sizeof(row), .version = FX_Z63_MENU3_VERSION,
        .group = Z63_VN_MENU_GROUP, .page_id = Z63_VN_PAGE_FILE,
        .group_key = Z63_VN_M3_GROUP_GRADES, .option_id = Z63_VN_FILE_EXTRA_BASE,
    };
    for (unsigned mode = 0u; mode < 6u; ++mode) {
        FxServiceReply rep;
        FxZ63Menu3GradePick pick = {.commit = confirm_grade};
        uint64_t batch = mode >= 3u ? other : owner;
        int abort_batch = mode != 2u && mode != 4u;
        fx_z63_menu3_reset();
        assert(fx_z63_menu3_prepare_grade(0u, NULL) == 0);
        assert(call_m3(owner, FX_Z63_MENU3_MUTEX_OPTION, &row, sizeof(row), &rep) == FX_OK);
        uint32_t handle = (uint32_t)rep.value[0];
        assert(fx_z63_menu3_prepare_grade(1u, &pick) == 1);
        assert(call_m3(batch, FX_Z63_MENU3_BATCH_BEGIN, NULL, 0u, &rep) == FX_OK);
        assert(fx_z63_menu3_prepare_grade(0u, NULL) < 0);
        assert(fx_z63_menu3_dispatch_grade(row.option_id, 0, &pick) == 1);
        if (mode == 1u || mode == 2u)
            assert(call_m3(owner, FX_Z63_MENU3_UNREGISTER, &handle, sizeof(handle), &rep) == FX_OK);
        if (mode == 3u || mode == 4u) fx_z63_menu3_detach_token(owner);
        if (mode == 5u) fx_z63_menu3_detach_token(other);
        else assert(call_m3(batch, abort_batch ? FX_Z63_MENU3_BATCH_ABORT : FX_Z63_MENU3_BATCH_COMMIT,
                            NULL, 0u, &rep) == FX_OK);
        int present = mode < 2u || mode == 5u;
        assert((fx_z63_menu3_prepare_grade(1u, NULL) > 0) == present);
        assert(fx_z63_menu3_active_mutex(row.group, row.page_id, row.group_key) ==
               (present ? row.option_id : 0u));
        if (present) {
            FxZ63Menu3Event ev;
            assert(call_m3(owner, FX_Z63_MENU3_POLL_EVENT, NULL, 0u, &rep) == FX_OK);
            memcpy(&ev, rep.data, sizeof(ev));
            assert(ev.handle == handle && ev.kind == FX_Z63_M3_EV_MUTEX_SELECT);
        }
        assert(call_m3(owner, FX_Z63_MENU3_POLL_EVENT, NULL, 0u, &rep) == FX_EMPTY);
    }
}

int main(void) {
    grade_batch();
    FxServiceReply rep;
    const uint64_t A = 0x101u, B = 0x202u;
    fx_z63_menu3_reset();
    fx_z63_menu3_set_providers(fake_facts, fake_gate);
    g_facts = (FxZ63Menu3Facts){.master_on = 1u, .video_file_type = 3u, .video_tone = 2u, .locale = 0u,
        .valid_mask = M3_CONDS_SUPPORTED};
    g_gate_mask = (1u << 14);

    /* 1. Caps query */
    assert(call_m3(A, FX_Z63_MENU3_QUERY_CAPS, 0, 0u, &rep) == FX_OK);
    FxZ63Menu3Caps caps;
    assert(rep.bytes == sizeof(caps));
    memcpy(&caps, rep.data, sizeof(caps));
    assert(caps.version == FX_Z63_MENU3_VERSION && caps.ops_mask == FX_Z63_M3_CAP_ALL);
    assert(caps.context_mask == 7u && caps.key_mask == ((1u << FX_Z63_M3_KEY_FN3) | (1u << FX_Z63_M3_KEY_RIGHT)));
    assert(caps.imenu_page_mask == (1u << FX_Z63_M3_IMENU_VIDEO));
    assert(caps.reserved[0] == caps.context_mask && caps.reserved[1] == caps.key_mask && caps.reserved[2] == caps.imenu_page_mask);
    assert(!(caps.cond_mask & M3_COND_BIT(FX_Z63_M3_COND_PLAYBACK_MODE)));
    assert(caps.list_targets_mask == (1u << FX_Z63_M3_LIST_GENERIC));
    assert(FX_Z63_MENU3_SET_VALUE == 17u && FX_Z63_MENU3_QUERY_CONDITION == 18u && FX_Z63_MENU3_QUERY_TARGET == 19u);
    check_fixed_targets(A);
    assert(!fx_z63_menu3_take_dirty());
    FxZ63Menu3Cond probe[FX_Z63_MENU3_COND_MAX] = {0};
    assert(fx_z63_menu3_eval_conds(probe) && !reads);
    for (uint16_t k = FX_Z63_M3_COND_PHOTO_AREA_EQ; k <= FX_Z63_M3_COND_AF_MODE_EQ; ++k) {
        assert(caps.cond_mask & M3_COND_BIT(k));
        reads = 0;
        probe[0] = (FxZ63Menu3Cond){k, 0, 0, k == FX_Z63_M3_COND_PHOTO_AREA_MASK ? 1u : 0u};
        assert(fx_z63_menu3_eval_conds(probe) && reads == M3_COND_BIT(k));
        check_condition(A, probe[0], 1u, 1u);
        g_facts.valid_mask &= ~M3_COND_BIT(k);
        assert(!fx_z63_menu3_eval_conds(probe));
        probe[0].flags = FX_Z63_M3_COND_NOT;
        assert(!fx_z63_menu3_eval_conds(probe));
        check_condition(A, probe[0], 0u, 0u);
        g_facts.valid_mask |= M3_COND_BIT(k);
        check_condition(A, probe[0], 1u, 0u);
    }
    available = 0;
    for (uint16_t k = 1; k < FX_Z63_M3_COND_KIND_COUNT; ++k) {
        probe[0] = (FxZ63Menu3Cond){k, FX_Z63_M3_COND_NOT, UINT32_MAX, 8u};
        assert(!fx_z63_menu3_eval_conds(probe));
        check_condition(A, probe[0], 0u, 0u);
        probe[0].flags = 0;
        assert(!fx_z63_menu3_eval_conds(probe));
    }
    available = 1;
    g_facts.playback_mode = 1;
    g_facts.valid_mask |= M3_COND_BIT(FX_Z63_M3_COND_PLAYBACK_MODE);
    probe[0] = (FxZ63Menu3Cond){FX_Z63_M3_COND_PLAYBACK_MODE, FX_Z63_M3_COND_NOT, 0, 0};
    assert(!fx_z63_menu3_eval_conds(probe));
    probe[0].flags = 0;
    assert(!fx_z63_menu3_eval_conds(probe));
    probe[0] = (FxZ63Menu3Cond){FX_Z63_M3_COND_PHOTO_AREA_MASK, FX_Z63_M3_COND_NOT, 0, 1u};
    g_facts.photo_area = 32u;
    assert(!fx_z63_menu3_eval_conds(probe));
    g_facts.photo_area = 4u;
    assert(fx_z63_menu3_eval_conds(probe));
    probe[0].kind = UINT16_MAX;
    assert(!fx_z63_menu3_eval_conds(probe));
    assert(call_m3(A, FX_Z63_MENU3_QUERY_CONDITION, probe, sizeof(probe[0]), &rep) == FX_ARGUMENT);
    probe[0] = (FxZ63Menu3Cond){FX_Z63_M3_COND_ALWAYS, FX_Z63_M3_COND_OR, 0, 0};
    assert(call_m3(A, FX_Z63_MENU3_QUERY_CONDITION, probe, sizeof(probe[0]), &rep) == FX_ARGUMENT);
    assert(call_m3(A, FX_Z63_MENU3_QUERY_CONDITION, probe, sizeof(probe), &rep) == FX_ARGUMENT);

    /* 2. AGENTS.md §0: Extensions category pages rejected */
    FxZ63Menu3Subpage ext_bad = {
        .size = sizeof(FxZ63Menu3Subpage), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x7011u, .stock_row_id = 1u,
        .target_kind = FX_Z63_M3_TARGET_OWN_PAGE,
    };
    assert(call_m3(A, FX_Z63_MENU3_ATTACH_SUBPAGE, &ext_bad, sizeof(ext_bad), &rep) == FX_ARGUMENT);

    /* 3. ATTACH_SUBPAGE + condition + conflict arbitration */
    FxZ63Menu3Subpage sub = {
        .size = sizeof(FxZ63Menu3Subpage), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x117u, .stock_row_id = 0x31bau,
        .target_kind = FX_Z63_M3_TARGET_M2_SUBPAGE, .target_handle = 42u,
        .cond = {
            {FX_Z63_M3_COND_VIDEO_FILE_TYPE_EQ, 0u, 0u, 3u},
            {FX_Z63_M3_COND_FEATURE_GATE_ON, 0u, 14u, 0u},
        },
    };
    assert(call_m3(A, FX_Z63_MENU3_ATTACH_SUBPAGE, &sub, sizeof(sub), &rep) == FX_OK);
    uint32_t tk = 0u, th = 0u; uint64_t tok = 0u;
    assert(fx_z63_menu3_lookup_subpage(2u, 0x117u, 0x31bau, &tk, &th, &tok) == 1);
    assert(tk == FX_Z63_M3_TARGET_M2_SUBPAGE && th == 42u && tok == A);
    assert(call_m3(B, FX_Z63_MENU3_ATTACH_SUBPAGE, &sub, sizeof(sub), &rep) == FX_BUSY);
    g_facts.video_file_type = 4u; /* ProRes -> cond false */
    assert(fx_z63_menu3_lookup_subpage(2u, 0x117u, 0x31bau, &tk, &th, &tok) == 0);
    g_facts.video_file_type = 3u;

    /* 4. MUTEX_OPTION + KEEP_GATE stock return */
    FxZ63Menu3Mutex mx = {
        .size = sizeof(FxZ63Menu3Mutex), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x117u, .group_key = 1u, .option_id = 11u,
        .flags = FX_Z63_M3_FLAG_KEEP_GATE, .id = "vcl.slog3", .badge = "S-Log3",
        .cond = {{FX_Z63_M3_COND_VIDEO_FILE_TYPE_MASK, 0u, 0u, (1u << 3)}},
    };
    assert(call_m3(A, FX_Z63_MENU3_MUTEX_OPTION, &mx, sizeof(mx), &rep) == FX_OK);
    assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x117u, 1u, 11u, 0) == 1);
    assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x117u, 1u, 99u, 0) == 0);
    available = 0;
    assert(fx_z63_menu3_active_mutex(2u, 0x117u, 1u) == 0u);
    available = 1;
    assert(fx_z63_menu3_active_mutex(2u, 0x117u, 1u) == 11u);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    FxZ63Menu3Event ev; memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_MUTEX_SELECT && ev.row_or_option == 11u);
    assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x117u, 1u, 0u, 1) == 1);
    assert(fx_z63_menu3_active_mutex(2u, 0x117u, 1u) == 0u);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_STOCK_SELECT && ev.value == 1u); /* KEEP_GATE */

    /* A preference restored by a WLM must also be deselected by the stock row. */
    FxZ63Menu3SetValue mark = {.handle = ev.handle, .value = 1};
    assert(call_m3(B, FX_Z63_MENU3_SET_VALUE, &mark, sizeof mark, &rep) == FX_CAPABILITY);
    assert(call_m3(A, FX_Z63_MENU3_SET_VALUE, &mark, sizeof mark, &rep) == FX_OK);
    assert(fx_z63_menu3_active_mutex(2u, 0x117u, 1u) == 11u);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    mark.value = 2;
    assert(call_m3(A, FX_Z63_MENU3_SET_VALUE, &mark, sizeof mark, &rep) == FX_ARGUMENT);
    assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x117u, 1u, 0u, 1) == 1);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_STOCK_SELECT && !ev.row_or_option);
    assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x117u, 1u, 0u, 1) == 0);

    /* A cold-start R3D preference has no active marker yet. */
    FxZ63Menu3Mutex r3d = {
        .size = sizeof(r3d), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x116u, .group_key = 2u, .option_id = 0x31e1u,
        .flags = FX_Z63_M3_FLAG_KEEP_GATE, .id = "r3d.mode",
        .cond = {{FX_Z63_M3_COND_FEATURE_GATE_ON, 0u, 14u, 0u}},
    };
    assert(call_m3(B, FX_Z63_MENU3_MUTEX_OPTION, &r3d, sizeof(r3d), &rep) == FX_OK);
    uint32_t r3d_h = (uint32_t)rep.value[0];
    assert(fx_z63_menu3_active_mutex(2u, 0x116u, 2u) == 0u);
    assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x116u, 2u, 0x3184u, 1) == 1);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    assert(call_m3(B, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.handle == r3d_h && ev.kind == FX_Z63_M3_EV_STOCK_SELECT &&
           ev.row_or_option == 0x3184u && ev.value == 1u);
    g_gate_mask = 0u;
    assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x116u, 2u, 0x3184u, 1) == 0);
    g_gate_mask = (1u << 14);
    assert(call_m3(B, FX_Z63_MENU3_UNREGISTER, &r3d_h, sizeof(r3d_h), &rep) == FX_OK);

    /* A manual stock pick must cancel a pending restore even before the
     * first SET_VALUE marker. An active non-first option gets just one event. */
    for (unsigned k = 0; k < 2u; ++k) {
        uint32_t group = k ? 3u : 1u, first = k ? 0x7200u : 11821u, stock = k ? 0x31bau : 0x31b9u;
        FxZ63Menu3Mutex opt = r3d;
        opt.group_key = group;
        uint32_t handles[2];
        for (unsigned i = 0; i < 2u; ++i) {
            opt.option_id = first + i;
            assert(call_m3(B, FX_Z63_MENU3_MUTEX_OPTION, &opt, sizeof opt, &rep) == FX_OK);
            handles[i] = (uint32_t)rep.value[0];
        }
        for (unsigned i = 0; i < 2u; ++i) {
            if (i) {
                FxZ63Menu3SetValue selected = {handles[i], 1};
                assert(call_m3(B, FX_Z63_MENU3_SET_VALUE, &selected, sizeof selected, &rep) == FX_OK);
            }
            assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x116u, group, stock, 1) == 1);
            assert(call_m3(B, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
            memcpy(&ev, rep.data, sizeof ev);
            assert(ev.kind == FX_Z63_M3_EV_STOCK_SELECT && ev.handle == handles[i] && ev.row_or_option == stock);
            assert(call_m3(B, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
        }
        if (!k) {
            grade_result = 0;
            assert(!fx_z63_menu3_dispatch_mutex_pick(2u, 0x116u, group, first, 0));
            assert(last_grade == 1u && !fx_z63_menu3_active_mutex(2u, 0x116u, group));
            assert(call_m3(B, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
            grade_result = 2;
            assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x116u, group, first + 1u, 0));
            assert(last_grade == 2u && fx_z63_menu3_active_mutex(2u, 0x116u, group) == first + 1u);
            FxZ63Menu3SetValue late = {handles[0], 1};
            assert(call_m3(B, FX_Z63_MENU3_SET_VALUE, &late, sizeof late, &rep) == FX_OK);
            assert(fx_z63_menu3_active_mutex(2u, 0x116u, group) == first + 1u);
            assert(fx_z63_menu3_dispatch_mutex_pick(2u, 0x116u, group, stock, 1));
            assert(last_grade == 0u && !fx_z63_menu3_active_mutex(2u, 0x116u, group));
            for (unsigned n = 0; n < 2u; ++n)
                assert(call_m3(B, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
            grade_result = 1;
        }
        for (unsigned i = 0; i < 2u; ++i)
            assert(call_m3(B, FX_Z63_MENU3_UNREGISTER, &handles[i], sizeof handles[i], &rep) == FX_OK);
    }

    /* 5. INSERT_ROW + BADGE_BIND + OVERRIDE_TEXT + ROW_STATE */
    FxZ63Menu3Insert ins = {
        .size = sizeof(FxZ63Menu3Insert), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x116u, .anchor_row_id = 0x31b9u,
        .position = FX_Z63_M3_POS_AFTER, .control = 1u, .id = "r3d.opt",
    };
    assert(call_m3(A, FX_Z63_MENU3_INSERT_ROW, &ins, sizeof(ins), &rep) == FX_OK);
    uint32_t ins_h = (uint32_t)rep.value[0];

    FxZ63Menu3Badge bg = {
        .size = sizeof(FxZ63Menu3Badge), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x117u, .row_id = 0x31bau, .label = { 'H','i','g','h',0 },
    };
    assert(call_m3(A, FX_Z63_MENU3_BADGE_BIND, &bg, sizeof(bg), &rep) == FX_OK);
    uint16_t blab[FX_Z63_MENU3_LIST_LABEL_UTF16] = {0};
    assert(fx_z63_menu3_lookup_badge(2u, 0x117u, 0x31bau, blab) == 1 && blab[0] == 'H');

    FxZ63Menu3TextOverride to = {
        .size = sizeof(FxZ63Menu3TextOverride), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x116u, .stock_row_id = 0x31b9u,
        .title_zh = { 'Z','H',0 }, .title_en = { 'E','N',0 },
    };
    assert(call_m3(A, FX_Z63_MENU3_OVERRIDE_TEXT, &to, sizeof(to), &rep) == FX_OK);
    const uint16_t *tptr = 0, *hptr = 0;
    assert(fx_z63_menu3_lookup_text_override(2u, 0x116u, 0x31b9u, 1u, &tptr, &hptr) == 1 && tptr[0] == 'E');

    FxZ63Menu3RowState rs = {
        .size = sizeof(FxZ63Menu3RowState), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x116u, .stock_row_id = 0x31b9u, .visible = 1u, .enabled = 0u,
    };
    assert(call_m3(A, FX_Z63_MENU3_ROW_STATE, &rs, sizeof(rs), &rep) == FX_OK);
    int vis = 0, en = 1;
    assert(fx_z63_menu3_lookup_row_state(2u, 0x116u, 0x31b9u, &vis, &en) == 1 && vis == 1 && en == 0);

    /* 6. LIST_EXTEND chunked upload + pick */
    FxZ63Menu3ListExtend le;
    memset(&le, 0, sizeof(le));
    le.size = sizeof(le); le.version = FX_Z63_MENU3_VERSION;
    le.target_kind = FX_Z63_M3_LIST_GRID_STILL; le.total = 10u; le.offset = 0u; le.count = 8u;
    for (uint32_t i = 0u; i < 8u; ++i) { le.values[i] = 100u + i; le.labels[i][0] = (uint16_t)('A' + i); }
    assert(call_m3(A, FX_Z63_MENU3_LIST_EXTEND, &le, sizeof(le), &rep) == FX_OK);
    le.offset = 8u; le.count = 2u; le.values[0] = 108u; le.values[1] = 109u;
    assert(call_m3(A, FX_Z63_MENU3_LIST_EXTEND, &le, sizeof(le), &rep) == FX_OK);
    uint32_t vals[16] = {0};
    assert(fx_z63_menu3_list_items(FX_Z63_M3_LIST_GRID_STILL, 0u, 0u, 0u, vals, 0, 16u) == 10u);
    assert(vals[9] == 109u);
    assert(fx_z63_menu3_dispatch_list_pick(FX_Z63_M3_LIST_GRID_STILL, 0u, 0u, 0u, 108u) == 1);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_LIST_PICK && ev.value == 108u);

    /* 7. VALUE_SLIDER clamping + ROW_VALUE_EQ predicate + owner isolation */
    FxZ63Menu3Slider sl = {
        .size = sizeof(FxZ63Menu3Slider), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x117u, .min_val = 0, .max_val = 100, .step = 5, .value = 50,
        .id = "lut.str",
    };
    assert(call_m3(A, FX_Z63_MENU3_VALUE_SLIDER, &sl, sizeof(sl), &rep) == FX_OK);
    uint32_t sl_h = (uint32_t)rep.value[0];
    FxZ63Menu3SetValue sv = {.handle = sl_h, .value = 150};
    assert(call_m3(B, FX_Z63_MENU3_SET_VALUE, &sv, sizeof(sv), &rep) == FX_CAPABILITY);
    assert(call_m3(A, FX_Z63_MENU3_SET_VALUE, &sv, sizeof(sv), &rep) == FX_OK);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_SLIDER_CHANGE && ev.value == 100u);
    FxZ63Menu3Cond rv[FX_Z63_MENU3_COND_MAX] = {{FX_Z63_M3_COND_ROW_VALUE_EQ, 0u, sl_h, 100u}};
    check_condition(A, rv[0], 1u, 1u);
    check_condition(B, rv[0], 0u, 0u);
    assert(fx_z63_menu3_eval_conds(rv) == 1);
    rv[0].flags = FX_Z63_M3_COND_NOT;
    assert(fx_z63_menu3_eval_conds(rv) == 0);

    /* 8. KEY_SHORTCUT + PAGE_HOOK + IMENU_BIND */
    FxZ63Menu3Shortcut sc = {
        .size = sizeof(FxZ63Menu3Shortcut), .version = FX_Z63_MENU3_VERSION,
        .context = FX_Z63_M3_CTX_VIDEO, .key_role = FX_Z63_M3_KEY_FN3,
        .target_kind = FX_Z63_M3_TARGET_EVENT_ONLY,
    };
    assert(call_m3(A, FX_Z63_MENU3_KEY_SHORTCUT, &sc, sizeof(sc), &rep) == FX_OK);
    assert(call_m3(B, FX_Z63_MENU3_KEY_SHORTCUT, &sc, sizeof(sc), &rep) == FX_BUSY);
    assert(fx_z63_menu3_dispatch_shortcut(FX_Z63_M3_CTX_VIDEO, FX_Z63_M3_KEY_FN3) == 1);
    sc.key_role = FX_Z63_M3_KEY_FN1;
    assert(call_m3(A, FX_Z63_MENU3_KEY_SHORTCUT, &sc, sizeof(sc), &rep) == FX_CAPABILITY);
    sc.key_role = UINT32_MAX;
    assert(call_m3(A, FX_Z63_MENU3_KEY_SHORTCUT, &sc, sizeof(sc), &rep) == FX_ARGUMENT);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);

    FxZ63Menu3PageHook ph = {
        .size = sizeof(FxZ63Menu3PageHook), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x117u, .event_mask = FX_Z63_M3_HOOK_ENTER | FX_Z63_M3_HOOK_EXIT,
    };
    assert(call_m3(A, FX_Z63_MENU3_PAGE_HOOK, &ph, sizeof(ph), &rep) == FX_OK);
    fx_z63_menu3_notify_page(2u, 0x117u, 1);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_PAGE_ENTER);

    FxZ63Menu3ImenuBind im = {
        .size = sizeof(FxZ63Menu3ImenuBind), .version = FX_Z63_MENU3_VERSION,
        .imenu_page = FX_Z63_M3_IMENU_VIDEO, .slot_index = 2u,
        .target_kind = FX_Z63_M3_TARGET_TOGGLE_ROW, .target_handle = ins_h,
    };
    assert(call_m3(A, FX_Z63_MENU3_IMENU_BIND, &im, sizeof(im), &rep) == FX_OK);
    assert(call_m3(B, FX_Z63_MENU3_IMENU_BIND, &im, sizeof(im), &rep) == FX_BUSY);
    im.imenu_page = FX_Z63_M3_IMENU_PHOTO;
    assert(call_m3(B, FX_Z63_MENU3_IMENU_BIND, &im, sizeof(im), &rep) == FX_CAPABILITY);

    /* 9. ATOMIC_BATCH rollback + cross-owner guard */
    assert(call_m3(B, FX_Z63_MENU3_BATCH_BEGIN, 0, 0u, &rep) == FX_OK);
    FxZ63Menu3RowState brs = rs; brs.stock_row_id = 0x31bbu;
    assert(call_m3(A, FX_Z63_MENU3_ROW_STATE, &brs, sizeof(brs), &rep) == FX_BUSY);
    assert(call_m3(B, FX_Z63_MENU3_ROW_STATE, &brs, sizeof(brs), &rep) == FX_OK);
    assert(fx_z63_menu3_lookup_row_state(2u, 0x116u, 0x31bbu, &vis, &en) == 1);
    assert(call_m3(B, FX_Z63_MENU3_BATCH_ABORT, 0, 0u, &rep) == FX_OK);
    assert(fx_z63_menu3_lookup_row_state(2u, 0x116u, 0x31bbu, &vis, &en) == 0);

    /* 10. INSERT_ROW options + parent-scoped co-attachment + row dispatch + dirty */
    FxZ63Menu3Insert opt_row = {
        .size = sizeof(FxZ63Menu3Insert), .version = FX_Z63_MENU3_VERSION,
        .group = 2u, .page_id = 0x117u, .anchor_row_id = 0x30fcu,
        .position = FX_Z63_M3_POS_AFTER, .control = 2u, .order = 15,
        .option_count = 3u, .value = 0u, .id = "nlog.nr",
        .title_zh = { 'N','R',0 }, .options = { { 'O','F','F',0 }, { 'L','O',0 }, { 'H','I',0 } },
        .cond = {
            {FX_Z63_M3_COND_PARENT_ROW_EQ, 0u, 0u, 0x30fcu},
            {FX_Z63_M3_COND_PARENT_ROW_EQ, FX_Z63_M3_COND_OR, 0u, 0x30ffu},
        },
    };
    assert(call_m3(B, FX_Z63_MENU3_INSERT_ROW, &opt_row, sizeof(opt_row), &rep) == FX_OK);
    uint32_t nr_h = (uint32_t)rep.value[0];
    /* Re-register with same (token, id) deduplicates handle */
    assert(call_m3(B, FX_Z63_MENU3_INSERT_ROW, &opt_row, sizeof(opt_row), &rep) == FX_OK);
    assert((uint32_t)rep.value[0] == nr_h);
    assert(fx_z63_menu3_has_child_for_row(2u, 0x117u, 0x30fcu) == 2u);
    assert(fx_z63_menu3_has_child_for_row(2u, 0x117u, 0x30ffu) == 2u);
    assert(fx_z63_menu3_has_child_for_row(2u, 0x117u, 0x30fbu) == 0u);
    FxZ63Menu3RenderRow rr[4];
    assert(fx_z63_menu3_collect_for_parent(2u, 0x117u, 0x30fcu, rr, 4u) == 1u);
    assert(rr[0].option_count == 3u && rr[0].options[2][0] == 'H');
    /* Collecting for a preview does not itself enter that parent. */
    assert(fx_z63_menu3_dispatch_row_action(nr_h) == 0);
    assert(call_m3(B, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    fx_z63_menu3_set_parent_row(0x30fcu);
    assert(fx_z63_menu3_dispatch_row_action(nr_h) == 1);
    assert(call_m3(B, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_M3_EV_CHOICE && ev.value == 1u);
    fx_z63_menu3_set_parent_row(0x30fbu);
    int rvis = 1, ren = 1;
    assert(fx_z63_menu3_is_row_active(nr_h, &rvis, &ren) == 0 && rvis == 0);
    fx_z63_menu3_set_parent_row(0x30ffu);
    assert(fx_z63_menu3_is_row_active(nr_h, &rvis, &ren) == 1 && rvis == 1 && ren == 1);
    fx_z63_menu3_set_parent_row(0u);
    assert(fx_z63_menu3_lookup_imenu(FX_Z63_M3_IMENU_VIDEO, 2u, &tk, &th, &tok) == 1);
    assert(fx_z63_menu3_dispatch_imenu(FX_Z63_M3_IMENU_VIDEO, 2u) == 1);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_OK);
    assert(fx_z63_menu3_take_dirty() == 1u);
    assert(fx_z63_menu3_take_dirty() == 0u);

    /* 11. DETACH cleans up everything owned by A */
    assert(!fx_z63_menu3_handle_retired(sl_h));
    fx_z63_menu3_detach_token(A);
    assert(fx_z63_menu3_handle_retired(sl_h));
    assert(fx_z63_menu3_lookup_subpage(2u, 0x117u, 0x31bau, &tk, &th, &tok) == 0);
    assert(fx_z63_menu3_lookup_badge(2u, 0x117u, 0x31bau, blab) == 0);
    assert(fx_z63_menu3_lookup_text_override(2u, 0x116u, 0x31b9u, 0u, &tptr, &hptr) == 0);
    assert(fx_z63_menu3_lookup_row_state(2u, 0x116u, 0x31b9u, &vis, &en) == 0);
    assert(fx_z63_menu3_list_items(FX_Z63_M3_LIST_GRID_STILL, 0u, 0u, 0u, vals, 0, 16u) == 0u);
    assert(call_m3(A, FX_Z63_MENU3_POLL_EVENT, 0, 0u, &rep) == FX_EMPTY);
    /* Slot freed -> B can now claim it */
    assert(call_m3(B, FX_Z63_MENU3_ATTACH_SUBPAGE, &sub, sizeof(sub), &rep) == FX_OK);

    puts("PASS z63.menu v3 all primitives");
    return 0;
}
