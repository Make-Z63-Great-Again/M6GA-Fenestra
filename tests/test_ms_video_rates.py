"""Host checks for camera.video.quality v2 and camera.video.prores v1."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'
H265 = MS / 'rewrite/h265_quality/src'
PRORES = MS / 'rewrite/prores_grades/src'
LOCKED_FACTS = ('RWPR_FACT_PHASE_VERIFIED=0', 'RWHQ_FACT_RATE_USERS_VERIFIED=0',
                'RWHQ_FACT_SESSION_VERIFIED=0')

HARNESS = r'''
#include <assert.h>
#include <string.h>
#include "services.h"
#include "recording_state.h"
#include "rewrite_port.h"
#include "port_video_rates.h"
#include "port_opengate.h"
#include "ms_addrs.h"
#include "h265_quality_firmware.h"
#include "h265_quality_port.h"
#include "h265_quality_rule.h"
#include "prores_grades_description.h"
#include "prores_grades_firmware.h"
#include "prores_grades_port.h"
#include "prores_grades_rate.h"
#include "prores_grades_writer.h"

static int master = 1, ready = 1;
int fx_z63_port_master_on(void) { return master; }
int fx_z63_app_ready(void) { return ready; }

static void expect_take(uint32_t session, uint32_t phase) {
    FxZ63RecordingSnapshot take = fx_z63_recording_snapshot();
    assert(take.session == session && take.phase == phase);
    assert(fx_z63_recording_preset_session() == (phase == FX_Z63_RECORDING_FINISHING ? 0u : session));
    assert(rwhq_port_recording_session() == session && (uint32_t)rwpr_port_recording_phase() == phase);
    FxServiceRequest query = {0};
    FxServiceReply answer = {0};
    ProresGradeStatus status;
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_STATUS, &query, &answer) == FX_OK);
    assert(answer.bytes == sizeof status);
    memcpy(&status, answer.data, sizeof status);
    assert(status.recording == phase && status.recordings == session);
}

static void test_recording(void) {
    expect_take(0, FX_Z63_RECORDING_IDLE);
    fx_z63_recording_opened(0, 1);
    fx_z63_recording_resolve(0, 1, 1, 1);
    assert(!fx_z63_recording_stopping());
    fx_z63_recording_finish(0);
    expect_take(0, FX_Z63_RECORDING_IDLE);

    uint32_t first = fx_z63_recording_begin();
    assert(first && (first & 0x7fffu));
    expect_take(first, FX_Z63_RECORDING_PREPARE);
    fx_z63_recording_task_reply(1, 0, 1); /* rejected before launching a writer, no stop */
    expect_take(0, FX_Z63_RECORDING_IDLE);

    uint32_t next = fx_z63_recording_begin();
    assert(next != first);
    fx_z63_recording_opened(first, 1);
    fx_z63_recording_resolve(first, 1, 0, 1);
    fx_z63_recording_task_reply(1, 1, 3); /* setup reply alone is not a successful open */
    fx_z63_recording_task_reply(1, 0, 1); /* a later preflight reject owns no ticket */
    expect_take(next, FX_Z63_RECORDING_PREPARE);
    uint32_t cancelled = fx_z63_recording_aborting();
    assert(cancelled == next);
    expect_take(next, FX_Z63_RECORDING_FINISHING);
    fx_z63_recording_opened(next, 1);
    fx_z63_recording_resolve(next, 1, 1, 1);
    expect_take(next, FX_Z63_RECORDING_FINISHING);
    fx_z63_recording_finish(cancelled); /* error drain without a final stop */
    expect_take(0, FX_Z63_RECORDING_IDLE);

    uint32_t id = fx_z63_recording_begin();
    fx_z63_recording_opened(id, 1);
    fx_z63_recording_opened(id, 2); /* second writer cannot start a new take */
    fx_z63_recording_resolve(id, 0, 2, 1); /* alternate non-writer path */
    fx_z63_recording_resolve(id, 1, 0, 1); /* contradictory reject cannot release an open file */
    expect_take(id, FX_Z63_RECORDING_PREPARE);
    fx_z63_recording_task_reply(1, 1, 3);
    expect_take(id, FX_Z63_RECORDING_ACTIVE);
    fx_z63_recording_finish(id);
    fx_z63_recording_resolve(id, 1, 0, 1);
    expect_take(id, FX_Z63_RECORDING_ACTIVE);
    assert(!fx_z63_recording_aborting()); /* active writer must reach the final stop */
    expect_take(id, FX_Z63_RECORDING_FINISHING);
    fx_z63_recording_finish(cancelled);
    expect_take(id, FX_Z63_RECORDING_FINISHING);
    assert(fx_z63_recording_stopping() == id);
    fx_z63_recording_finish(id);
    expect_take(0, FX_Z63_RECORDING_IDLE);

    uint32_t last = id;
    for (unsigned i = 0; i < 65538; ++i) {
        id = fx_z63_recording_begin();
        assert((id & 0x7fffu) && ((id ^ last) & 0x7fffu));
        assert(fx_z63_recording_stopping() == id);
        fx_z63_recording_finish(last);
        assert(fx_z63_recording_session() == id);
        fx_z63_recording_finish(id);
        last = id;
    }
}

static unsigned calls;
static RwprVideoDescription description;
#ifdef SIMULATED_WRITER
static uint32_t encoder_copy, deny_buffer, deny_field, deny_copy, field, describe_result;
static uint8_t dispatched_grade;
#endif
static uint32_t rec_start = 0x94000400u, rec_stop = 0x94000400u;
static const uint64_t recorder_sites[] = {
    Z63_REC_RESOLVE_SITE, Z63_REC_DRAIN_SITE, Z63_REC_CANCEL_SITE,
    Z63_REC_ERROR_SITE, Z63_REC_H26X_WAIT_SITE, Z63_REC_PRORES_WAIT_SITE,
};
static uint64_t missing_site, stop_at;
static uint32_t encoder_call = RWHQ_FW_ENCODER_CALL_WORD;
static RwhqRow table[RWHQ_FW_ROWS];
static unsigned views;
static void (*on_table)(void);
#ifdef MENU_TEST
static void (*on_view)(void);
#endif
uint64_t fx_z63_opengate_prores_container(uint64_t obj, uint64_t a1, uint64_t a2, uint64_t a3,
                                         uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    assert(obj == 0x6000u && !(a1 | a2 | a3 | a4 | a5 | a6 | a7));
    ++calls;
    description = (RwprVideoDescription){.size = {0,0,0,86}, .data_format = {'a','p','c','h'},
        .height = {14,0}, .compressor_name = "\x13" "Apple ProRes 422 HQ"};
#ifdef SIMULATED_WRITER
    return describe_result;
#else
    return 0u;
#endif
}

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    ++views;
#ifdef MENU_TEST
    if (on_view) { void (*action)(void) = on_view; on_view = 0; action(); }
#endif
    static const uint32_t start = 0x14000400u, describe = 0x94000400u, invalid = 0;
    if (stop_at && at == stop_at) {
        stop_at = 0u;
        fx_z63_recording_stopping(); /* finish starts while a route is being checked */
    }
    static const uint32_t buffer_call = RWHQ_FW_BUFFER_CALL_WORD;
    if (at == Z63_REC_START_SITE) return (const uint8_t *)&rec_start;
    if (at == Z63_REC_STOP_SITE) return (const uint8_t *)&rec_stop;
    if (at && at == missing_site) return (const uint8_t *)&invalid;
    for (unsigned i = 0; i < sizeof recorder_sites / sizeof *recorder_sites; ++i)
        if (at == recorder_sites[i]) return (const uint8_t *)&describe;
    if (at == Z63_RWHQ_COPY_SITE) return (const uint8_t *)&start;
    if (at == RWHQ_FW_BUFFER_CALL) return (const uint8_t *)&buffer_call;
    if (at == RWHQ_FW_ENCODER_CALL) return (const uint8_t *)&encoder_call;
    static const uint32_t loads[] = {RWHQ_FW_PREFLIGHT_LOAD_WORD, RWHQ_FW_CONFIG_LOAD_WORD, RWHQ_FW_CHANNEL_COPY_WORD};
    if (at == RWHQ_FW_PREFLIGHT_LOAD) return (const uint8_t *)&loads[0];
    if (at == RWHQ_FW_CONFIG_LOAD) return (const uint8_t *)&loads[1];
    if (at == RWHQ_FW_CHANNEL_COPY) return (const uint8_t *)&loads[2];
    static const uint32_t classes[] = {RWHQ_FW_FRAME_COMPARE_WORD, RWHQ_FW_FRAME_SELECT_WORD,
                                       RWHQ_FW_BUFFER_RATE_LOAD_WORD, RWHQ_FW_BUFFER_SELECT_WORD};
    if (at == RWHQ_FW_FRAME_COMPARE) return (const uint8_t *)&classes[0];
    if (at == RWHQ_FW_FRAME_SELECT) return (const uint8_t *)&classes[1];
    if (at == RWHQ_FW_BUFFER_RATE_LOAD) return (const uint8_t *)&classes[2];
    if (at == RWHQ_FW_BUFFER_SELECT) return (const uint8_t *)&classes[3];
    if (at == RWHQ_FW_TABLE && bytes == sizeof table) {
        if (on_table) {
            void (*action)(void) = on_table;
            on_table = 0;
            action(); /* interleave after the stock copy, before publication */
        }
        return (const uint8_t *)table;
    }
#ifdef SIMULATED_WRITER
    static const uint32_t resume = RWPR_START_RESUME_WORD, entry = RWPR_DESCRIBE_ENTRY_WORD;
    static const uint8_t sample[86];
    static const uint64_t buffer = 0x7000u;
    if (at == 0x6000u + RWPR_DESCRIBE_BUFFER) return (const uint8_t *)&buffer;
    if (at == buffer && bytes == sizeof description) return deny_buffer ? 0 : (const uint8_t *)&description;
    if (at == RWPR_ENCODER_GRADE_COPY) return deny_copy ? 0 : (const uint8_t *)&encoder_copy;
    if (at == RWPR_DISPATCH_GRADE && bytes == 1u) return &dispatched_grade;
    if (at == RWPR_START_SITE) return (const uint8_t *)&start;
    if (at == RWPR_START_RESUME) return (const uint8_t *)&resume;
    static const uint32_t grades[] = {RWPR_COPY_CALL_WORD, RWPR_GRADE_LOAD_WORD, RWPR_DISPATCH_CALL_WORD};
    if (at == RWPR_COPY_CALL) return (const uint8_t *)&grades[0];
    if (at == RWPR_GRADE_LOAD) return (const uint8_t *)&grades[1];
    if (at == RWPR_DISPATCH_CALL) return (const uint8_t *)&grades[2];
    if (at == RWPR_DESCRIBE_CALL) return (const uint8_t *)&describe;
    if (at == RWPR_DESCRIBE_FUNCTION) return (const uint8_t *)&entry;
    if (at == RWPR_TEMPLATE && bytes == sizeof sample) return sample;
    if (at == RWPR_ENCODER_GRADE_FIELD) return deny_field ? 0 : (const uint8_t *)&field;
#endif
    assert(0 && "unexpected firmware access");
    return 0;
}

static uint32_t start_grade(uint32_t stock) {
    RwRegs regs = {.x[8] = stock, .x[9] = RWPR_ENCODER_GRADE_FIELD};
    rwpr_on_encoder_start(&regs);
#ifdef SIMULATED_WRITER
    field = (uint32_t)regs.x[8]; /* displaced stock store */
#endif
    return (uint32_t)regs.x[8];
}

static RwhqStatus rate_op(uint32_t op, uint32_t revision, FxResult expected) {
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    q.arg[2] = op;
    if (op == RWHQ_OP_SET) {
        RwhqRequest set = {sizeof set, RWHQ_VERSION, revision, 60u, RWHQ_FORMATS_ALL, 0u};
        q.bytes = sizeof set;
        memcpy(q.data, &set, sizeof set);
    }
    assert(fx_z63_h265_rate_service.shared(FX_RESOURCE_CALL, 0, 7u, &q, &a) == expected);
    RwhqStatus h;
    assert(a.bytes == sizeof h);
    memcpy(&h, a.data, sizeof h);
    return h;
}

static void copy_check(uint64_t caller, uint32_t bps) {
    RwhqRow out, want = table[49];
    want.bps = bps;
    assert(rwhq_copy_row_for(&out, &table[49], sizeof out, caller) == &out);
    assert(!memcmp(&out, &want, sizeof out));
}

static void expect_no_row(void) {
    RwhqStatus h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
    assert(!h.applied && h.row_result == RWHQ_ROW_NONE && !h.row && !h.width && !h.height && !h.bits);
    assert(!h.fps_num && !h.fps_den && !h.stock_bps && !h.target_bps);
}

static void expect_stock_row(void) {
    RwhqStatus h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
    assert(!h.writable && !h.applied && h.percent == 100u && !h.formats && !h.restoring);
#ifdef SIMULATED_WRITER
    assert(h.available && h.blocked_by == RWHQ_REASON_RECORDING);
#else
    assert(!h.available && h.blocked_by == RWHQ_REASON_UNVERIFIED);
#endif
    assert(h.row_result == RWHQ_ROW_FULL_RATE && h.row == 49u && h.stock_bps == 225000000u &&
           h.target_bps == h.stock_bps && h.width == 3840u && h.height == 2160u && h.bits == 10u &&
           h.fps_num == 30000u && h.fps_den == 1001u);
}

#ifdef SIMULATED_WRITER
static void test_display_rate_scale(void) {
    RwhqRow r = {.valid=1, .width_bits=(3840u << 16) | 10u, .height=2160u,
                 .fps_num=30000u, .fps_den=1001u, .bps=200000000u};
    const uint32_t stock_bps_div8 = 200000000u / 8u;
    /* 50% policy on 10-bit 4K lowers display rate to 25 MBps. */
    assert(rwhq_scale_display_bps(&r, stock_bps_div8, 50u, RWHQ_FORMAT_BIT(RWHQ_SIZE_3840, 1u)) == 12500000u);
    RwhqRow uhd = {.valid=1u, .width_bits=(3840u<<16)|10u, .height=2160u, .fps_num=60000u,
                   .fps_den=1001u, .unknown14=65566u, .unknown18=1u, .bps=400000000u, .unknown20=1u};
    const uint32_t raw = uhd.bps/8u;
    uint32_t exact = RWHQ_FACT_RATE_CLASS_VERIFIED ? 80000000u : 288000000u;
    assert(rwhq_scale_display_bps(&uhd, raw, 20u, RWHQ_FORMATS_ALL) == exact/8u);
    assert(rwhq_scale_display_bps(&uhd, raw, 10u, RWHQ_FORMATS_ALL) == 288000000u/8u);
    uhd.unknown20 = 2u;
    assert(rwhq_scale_display_bps(&uhd, raw, 20u, RWHQ_FORMATS_ALL) == 288000000u/8u);
    /* Format not selected by policy stays stock. */
    assert(rwhq_scale_display_bps(&r, stock_bps_div8, 50u, RWHQ_FORMAT_BIT(RWHQ_SIZE_3840, 0u)) == stock_bps_div8);
    /* 100% policy or stock percent keeps stock display rate. */
    assert(rwhq_scale_display_bps(&r, stock_bps_div8, 100u, RWHQ_FORMATS_ALL) == stock_bps_div8);
    assert(rwhq_scale_display_bps(&r, 0u, 50u, RWHQ_FORMATS_ALL) == 0u);
    /* Non-H.265 / unrecognized row stays stock. */
    RwhqRow h264 = {.valid=1, .width_bits=(1920u << 16) | 8u, .height=1080u, .fps_num=60u, .fps_den=1u, .bps=50000000u};
    /* H.264 row is outside rwhq_row_format valid range for 1080? Check rule behavior: only assert known 8K unknown row. */
    RwhqRow k8 = {.valid=1, .width_bits=(7680u << 16) | 10u, .height=4320u, .fps_num=30u, .fps_den=1u, .bps=800000000u};
    assert(rwhq_scale_display_bps(&k8, 100000000u, 50u, RWHQ_FORMATS_ALL) == 100000000u);
    (void)h264;
}
#endif
static void change_source(void) { table[49].bps = 110000000u; }
static void lose_contact(void) {
    master = 0;
    rwhq_recheck();
    master = 1;
}
static void reattach(void) {
    const FxZ63ModuleService *rate = &fx_z63_h265_rate_service;
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
}
static void next_take(void) {
    fx_z63_recording_stopped();
    fx_z63_recording_begin();
}
static void unchanged_copy(const void *from, uint64_t bytes) {
    unsigned char out[sizeof(RwhqRow) + 1];
    assert(bytes <= sizeof out);
    assert(rwhq_copy_row_for(out, from, bytes, RWHQ_FW_ENCODER_CALL_RETURN) == out);
    assert(!memcmp(out, from, (size_t)bytes));
}
static void h264_copy(void) { unchanged_copy(&table[1], sizeof table[1]); }

static void test_stock_observation(void) {
    const FxZ63ModuleService *rate = &fx_z63_h265_rate_service;
    const uint64_t encoder = RWHQ_FW_ENCODER_CALL_RETURN;
    table[49] = (RwhqRow){.valid=1, .width_bits=(3840u << 16) | 10u, .height=2160u,
                          .fps_num=30000u, .fps_den=1001u, .bps=225000000u};
    uint32_t take = fx_z63_recording_begin();
    views = 0;
    copy_check(encoder, 225000000u);
    rwhq_recheck();
    assert(!views); /* no listener or pending setting */
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
    expect_no_row();
    on_table = change_source;
    copy_check(encoder, 225000000u);
    assert(!on_table && table[49].bps == 110000000u);
    expect_stock_row(); /* sampled the copy, not a second read of the source */
    table[49].bps = 225000000u;
    fx_z63_recording_opened(take, 1);
    fx_z63_recording_task_reply(1, 1, 1);
    views = 0;
    copy_check(RWHQ_FW_BUFFER_CALL_RETURN, 225000000u);
    copy_check(0, 225000000u);
    assert(!views);
    expect_stock_row();

    table[13] = table[60] = table[49];
    unchanged_copy(&table[13], sizeof table[13]);
    assert(rate_op(RWHQ_OP_STATUS, 0u, FX_OK).row == 13u);
    unchanged_copy(&table[60], sizeof table[60]);
    assert(rate_op(RWHQ_OP_STATUS, 0u, FX_OK).row == 60u);
    /* Check both the source slot and the format of the copy. */
    table[0] = table[1] = table[12] = table[49];
    table[1].valid = table[13].valid = 0u;
    table[18] = table[49];
    table[18].width_bits = (7680u << 16) | 8u;
    table[18].height = 4320u;
    RwhqRow outside = table[49];
    const uint8_t *source = (const uint8_t *)&table + 49u * sizeof(RwhqRow);
    const void *bad[] = {&table[0], &table[1], &table[12], &table[13], &table[18], &outside, source + 1};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; ++i) {
        copy_check(encoder, 225000000u);
        unchanged_copy(bad[i], sizeof outside);
        expect_no_row();
    }
    for (unsigned size = 35; size <= 37; size += 2) {
        copy_check(encoder, 225000000u);
        unchanged_copy(source, size);
        expect_no_row();
    }
    copy_check(encoder, 225000000u);
    table[49].bps = 0u;
    copy_check(encoder, 0u);
    table[49].bps = 225000000u;
    expect_no_row();

    copy_check(encoder, 225000000u);
    master = 0;
    expect_no_row();
    master = 1;
    expect_no_row();
    copy_check(encoder, 225000000u);
    ready = 0;
    copy_check(encoder, 225000000u);
    ready = 1;
    expect_no_row();
    copy_check(encoder, 225000000u);
    missing_site = Z63_RWHQ_COPY_SITE;
    expect_no_row();
    missing_site = 0;
    expect_no_row();
    copy_check(encoder, 225000000u);
    missing_site = Z63_REC_H26X_WAIT_SITE;
    for (unsigned i = 0; i < 3; ++i) fx_z63_rewrite_tick();
    missing_site = 0;
    expect_no_row();
    copy_check(encoder, 225000000u);
    encoder_call ^= 1u;
    expect_no_row();
    encoder_call ^= 1u;
    expect_no_row();

    /* A late return must not republish the old copy after invalidation. */
    void (*interrupt[])(void) = {lose_contact, h264_copy, reattach, next_take};
    for (unsigned i = 0; i < sizeof interrupt / sizeof *interrupt; ++i) {
        on_table = interrupt[i];
        copy_check(encoder, 225000000u);
        assert(!on_table);
        expect_no_row();
    }
    copy_check(encoder, 225000000u);
    expect_stock_row();
    reattach();
    expect_no_row();
    copy_check(encoder, 225000000u);
    expect_stock_row();
    fx_z63_recording_stopping();
    expect_no_row();
    fx_z63_recording_stopped();
    expect_no_row();
    copy_check(encoder, 225000000u);
    fx_z63_recording_begin();
    expect_no_row();
    fx_z63_recording_stopped();
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
}

#ifdef SIMULATED_WRITER
static RwhqCopies copies(uint64_t lease, uint32_t after, FxResult expected) {
    FxServiceRequest q = {.bytes=sizeof after};
    FxServiceReply a = {0};
    q.arg[2] = RWHQ_OP_COPIES;
    memcpy(q.data, &after, sizeof after);
    assert(fx_z63_h265_rate_service.shared(FX_RESOURCE_CALL, 0, lease, &q, &a) == expected);
    RwhqCopies c = {0};
    if (expected == FX_OK) {
        assert(a.bytes == sizeof c);
        memcpy(&c, a.data, sizeof c);
        assert(c.version == RWHQ_COPIES_VERSION && c.count <= RWHQ_COPIES_MAX);
        assert(c.next == after + c.skipped + c.count);
    } else assert(!a.bytes);
    return c;
}

/* A whole take can fit between successive EL0 polls. Keep a separate, bounded
 * history, even when current STATUS must not report an old or idle row. */
static void test_copy_history(void) {
    const FxZ63ModuleService *rate = &fx_z63_h265_rate_service;
    const uint64_t encoder = RWHQ_FW_ENCODER_CALL_RETURN;
    table[49] = (RwhqRow){.valid=1, .width_bits=(3840u << 16) | 10u, .height=2160u,
                          .fps_num=30000u, .fps_den=1001u, .bps=225000000u};
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
    assert(!copies(7, 0, FX_OK).next);
    copies(8, 0, FX_STATE);
    copies(7, 1, FX_STALE);
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    q.arg[2] = RWHQ_OP_COPIES;
    assert(rate->shared(FX_RESOURCE_CALL, 0, 7u, &q, &a) == FX_ARGUMENT && !a.bytes);
    copy_check(encoder, 225000000u); /* idle */
    uint32_t t1 = fx_z63_recording_begin();
    copy_check(RWHQ_FW_BUFFER_CALL_RETURN, 225000000u);
    assert(!copies(7, 0, FX_OK).count);
    copy_check(encoder, 225000000u);
    fx_z63_recording_opened(t1, 1u);
    fx_z63_recording_task_reply(1, 1, 1);
    fx_z63_recording_stopping();
    expect_no_row();
    RwhqCopies c = copies(7, 0, FX_OK);
    assert(c.count == 1 && c.rows[0].session == t1 && c.rows[0].phase == FX_Z63_RECORDING_PREPARE);
    assert(c.rows[0].percent == 100 && c.rows[0].target_bps == 225000000u && !c.skipped);
    fx_z63_recording_stopped();
    RwhqStatus h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
    rate_op(RWHQ_OP_SET, h.revision, FX_OK);
    uint32_t t2 = fx_z63_recording_begin();
    fx_z63_recording_opened(t2, 1u);
    fx_z63_recording_task_reply(1, 1, 1);
    copy_check(encoder, 135000000u);
    fx_z63_recording_stopped();
    expect_no_row();
    assert(rate->shared(FX_RESOURCE_CALL, 0, 7u, &(FxServiceRequest){0}, &a) == FX_OK);
    assert(a.value[0] == RWHQ_COPIES_VERSION && a.value[1] == 2u);
    c = copies(7, 0, FX_OK);
    assert(c.count == 2 && c.rows[0].session == t1 && c.rows[1].session == t2);
    assert(c.rows[1].phase == FX_Z63_RECORDING_ACTIVE && c.rows[1].row == 49u);
    assert(c.rows[1].target_bps == 135000000u && c.rows[1].percent == 60);
    assert(copies(7, 1, FX_OK).count == 1 && !copies(7, 2, FX_OK).count);
    for (uint32_t i = 0; i < RWHQ_COPIES_MAX + 2; ++i) {
        t2 = fx_z63_recording_begin();
        copy_check(encoder, 135000000u);
        fx_z63_recording_stopped();
    }
    c = copies(7, 2, FX_OK);
    assert(c.count == RWHQ_COPIES_MAX && c.skipped == 2 && c.rows[c.count-1].session == t2);
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
    copies(7, 0, FX_STATE);
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
    assert(!copies(7, 0, FX_OK).count);
    /* A nested non-H.265 copy invalidates the current row, but the
     * completed H.265 copy remains useful evidence for a short clip. */
    fx_z63_recording_begin();
    on_table = h264_copy;
    copy_check(encoder, 225000000u);
    expect_no_row();
    assert(copies(7, 0, FX_OK).count == 1u);
    on_table = reattach;  /* same numeric lease, different owner generation */
    copy_check(encoder, 225000000u);
    expect_no_row();
    assert(!copies(7, 0, FX_OK).count);
    on_table = lose_contact;
    copy_check(encoder, 225000000u);
    expect_no_row();
    assert(!copies(7, 0, FX_OK).count);
    fx_z63_recording_stopped();
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
}

static void test_rate_reopen(void) {
    const FxZ63ModuleService *rate = &fx_z63_h265_rate_service;
    const uint64_t encoder = RWHQ_FW_ENCODER_CALL_RETURN;
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
    master = 0;
    fx_z63_rewrite_shutdown();
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
    master = 1;
    fx_z63_rewrite_resume();
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
    assert(rate_op(RWHQ_OP_STATUS, 0u, FX_OK).writable);
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
    for (unsigned during = 0; during <= 1; ++during) {
        assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
        RwhqStatus h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
        assert(h.writable && h.percent == 100u);
        rate_op(RWHQ_OP_SET, h.revision, FX_OK);
        if (during) {
            fx_z63_recording_begin();
            copy_check(encoder, 135000000u);
        }
        master = 0;
        fx_z63_rewrite_shutdown();
        master = 1;
        /* Power removal must stay closed until an explicit successful resume.
         * A gate re-enable starts with a new lease and a clean history. */
        assert(rate->shared(FX_RESOURCE_ATTACH, 0, 8u, 0, 0) == FX_STATE);
        copies(7u, 0u, FX_STATE);
        fx_z63_rewrite_resume();
        if (during) {
            assert(rate->shared(FX_RESOURCE_ATTACH, 0, 8u, 0, 0) == FX_BUSY);
            fx_z63_recording_stopped();
        }
        assert(rate->shared(FX_RESOURCE_ATTACH, 0, 8u, 0, 0) == FX_OK);
        assert(!copies(8u, 0u, FX_OK).count);
        assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
        assert(rate->shared(FX_RESOURCE_DETACH, 0, 8u, 0, 0) == FX_OK);
        assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
        h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
        assert(h.writable && h.percent == 100u);
        fx_z63_recording_begin();
        copy_check(encoder, 225000000u);
        fx_z63_recording_stopped();
        rate_op(RWHQ_OP_SET, h.revision, FX_OK);
        fx_z63_rewrite_resume(); /* redundant ON must not discard a fresh edit */
        fx_z63_recording_begin();
        copy_check(encoder, 135000000u);
        fx_z63_recording_stopped();
        assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
    }
}

static void test_rate(void) {
    const FxZ63ModuleService *rate = &fx_z63_h265_rate_service;
    const uint64_t encoder = RWHQ_FW_ENCODER_CALL_RETURN;
    table[49] = (RwhqRow){.valid=1, .width_bits=(3840u << 16) | 10u, .height=2160u,
                          .fps_num=30000u, .fps_den=1001u, .bps=225000000u};
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
    ready = 0;
    assert(!rate_op(RWHQ_OP_STATUS, 0u, FX_OK).available);
    ready = 1;
    RwhqStatus h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
    assert(h.available && h.writable && h.percent == 100u);
    for (unsigned i = 0; i < sizeof recorder_sites / sizeof *recorder_sites; ++i) {
        missing_site = recorder_sites[i];
        assert(!rate_op(RWHQ_OP_STATUS, 0u, FX_OK).available);
        assert(rwpr_writer_precheck() == FX_CAPABILITY);
    }
    const uint64_t rates[] = {RWHQ_FW_PREFLIGHT_LOAD, RWHQ_FW_CONFIG_LOAD, RWHQ_FW_CHANNEL_COPY};
    if (RWHQ_FACT_RATE_CLASS_VERIFIED) {
        const uint64_t classes[] = {RWHQ_FW_FRAME_COMPARE, RWHQ_FW_FRAME_SELECT,
                                    RWHQ_FW_BUFFER_RATE_LOAD, RWHQ_FW_BUFFER_SELECT};
        for (unsigned i = 0; i < sizeof classes / sizeof *classes; ++i) {
            missing_site = classes[i];
            assert(rate_op(RWHQ_OP_SET, h.revision, FX_CAPABILITY).blocked_by == RWHQ_REASON_CONTENT);
        }
        missing_site = 0;
    }
    const uint64_t grades[] = {RWPR_COPY_CALL, RWPR_GRADE_LOAD, RWPR_DISPATCH_CALL};
    for (unsigned i = 0; i < sizeof rates / sizeof *rates; ++i) {
        missing_site = rates[i];
        assert(rate_op(RWHQ_OP_SET, h.revision, FX_CAPABILITY).blocked_by == RWHQ_REASON_CONTENT);
        assert(rwpr_writer_precheck() == FX_OK);
        missing_site = grades[i];
        assert(rwpr_writer_precheck() == FX_INTEGRITY);
        assert(rate_op(RWHQ_OP_STATUS, 0u, FX_OK).writable);
    }
    missing_site = 0;
    assert(rate_op(RWHQ_OP_SET, 0u, FX_STALE).percent == 100u);
    h = rate_op(RWHQ_OP_SET, h.revision, FX_OK);
    assert(h.percent == 60u && !h.applied && h.formats == RWHQ_FORMATS_ALL);
    encoder_call ^= 1u;
    for (int i = 0; i < 3; ++i) fx_z63_rewrite_tick();
    encoder_call ^= 1u;
    assert(rate_op(RWHQ_OP_STATUS, 0u, FX_OK).percent == 100u);
    h = rate_op(RWHQ_OP_SET, h.revision, FX_STALE);
    h = rate_op(RWHQ_OP_SET, h.revision, FX_OK);
    copy_check(encoder, 225000000u);
    fx_z63_recording_begin();
    copy_check(RWHQ_FW_BUFFER_CALL_RETURN, 225000000u);
    copy_check(0u, 225000000u); /* no known encoder caller */
    assert(!rate_op(RWHQ_OP_STATUS, 0u, FX_OK).applied);
    master = 0;
    copy_check(encoder, 225000000u);
    master = 1;
    copy_check(encoder, 225000000u); /* a failed contact revokes the old request */
    fx_z63_recording_stopped();
    h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
    assert(h.percent == 100u && !h.formats);
    h = rate_op(RWHQ_OP_SET, h.revision, FX_OK);
    fx_z63_recording_begin();
    copy_check(encoder, 135000000u);
    h = rate_op(RWHQ_OP_CLEAR, 0u, FX_BUSY);
    assert(h.applied && h.row == 49u && h.stock_bps == 225000000u && h.target_bps == 135000000u);
    assert(table[49].bps == h.stock_bps);
    on_table = h264_copy;
    copy_check(encoder, 135000000u); /* an overlapping observation cannot cancel the policy */
    expect_no_row();
    const uint32_t take = fx_z63_recording_session();
    fx_z63_recording_opened(take, 1);
    expect_take(take, FX_Z63_RECORDING_PREPARE);
    copy_check(encoder, 135000000u);
    fx_z63_recording_task_reply(1, 1, 1);
    expect_take(take, FX_Z63_RECORDING_ACTIVE);
    copy_check(encoder, 135000000u);
    assert(rate_op(RWHQ_OP_CLEAR, 0u, FX_BUSY).applied);
    stop_at = RWHQ_FW_ENCODER_CALL;
    copy_check(encoder, 225000000u);
    assert(!stop_at);
    expect_take(take, FX_Z63_RECORDING_FINISHING);
    copy_check(encoder, 225000000u);
    fx_z63_recording_stopped();
    assert(!rate_op(RWHQ_OP_STATUS, 0u, FX_OK).applied);
    fx_z63_recording_begin();
    h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
    assert(!h.applied && !h.row_result && !h.target_bps);
    /* A synthetic high rate on the 4K30 row is outside the checked C2.01 families. */
    table[49].bps = 400000000u;
    copy_check(RWHQ_FW_BUFFER_CALL_RETURN, 400000000u);
    copy_check(encoder, 288000000u);
    h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
    assert(h.applied && h.row_result == RWHQ_ROW_SCALED && h.percent == 60u);
    assert(h.stock_bps == 400000000u && h.target_bps == 288000000u && table[49].bps == h.stock_bps);
    table[49].bps = 280000000u;
    copy_check(encoder, 240000000u);
    for (unsigned i = 0; i < 2; ++i) {
        table[49].bps = i ? 288000000u : 240000000u;
        copy_check(encoder, table[49].bps);
        h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
        assert(!h.applied && h.row_result == RWHQ_ROW_KEEPS_CLASS && h.stock_bps == h.target_bps);
    }
    fx_z63_recording_stopped();
    table[49].bps = 225000000u;
    rec_stop = Z63_REC_STOP_STOCK;
    h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
    assert(!h.available && !h.writable && h.percent == 100u);
    fx_z63_recording_begin();
    rate_op(RWHQ_OP_CLEAR, 0u, FX_BUSY);
    copy_check(encoder, 225000000u);
    fx_z63_recording_stopped();
    h = rate_op(RWHQ_OP_CLEAR, 0u, FX_OK);
    rec_stop = rec_start;
    encoder_call ^= 1u;
    assert(rate_op(RWHQ_OP_SET, h.revision, FX_CAPABILITY).blocked_by == RWHQ_REASON_CONTENT);
    encoder_call ^= 1u;
    assert(rate_op(RWHQ_OP_STATUS, 0u, FX_OK).percent == 100u);
    h = rate_op(RWHQ_OP_SET, h.revision, FX_OK);
    fx_z63_recording_begin();
    copy_check(encoder, 135000000u);
    assert(rate->shared(FX_RESOURCE_PANIC, 0, 7u, 0, 0) == FX_OK);
    copy_check(encoder, 135000000u); /* current take keeps its setting */
    fx_z63_recording_stopped();
    fx_z63_recording_begin();
    copy_check(encoder, 225000000u);
    fx_z63_recording_stopped();
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 8u, 0, 0) == FX_OK);
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 8u, 0, 0) == FX_OK);
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
    h = rate_op(RWHQ_OP_STATUS, 0u, FX_OK);
    rate_op(RWHQ_OP_SET, h.revision, FX_OK);
    uint32_t old = fx_z63_recording_begin();
    copy_check(encoder, 135000000u);
    fx_z63_recording_stopped();
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
    for (unsigned i = 0; i < 0x7fffu; ++i) {
        if ((fx_z63_recording_begin() & 0x7fffu) == (old & 0x7fffu)) break;
        fx_z63_recording_stopped();
    }
    assert((fx_z63_recording_session() & 0x7fffu) == (old & 0x7fffu));
    copy_check(encoder, 225000000u);
    fx_z63_recording_stopped();
}
#endif


#ifdef MENU_TEST
static FxPlatformOwner menu_owner = {.owner = 23u, .generation = 6u};
static FxPlatformOwner next_owner = {.owner = 23u, .generation = 7u};
static FxResult rate_call(FxPlatformOwner *owner, uint64_t token, uint32_t op,
                          const void *data, uint32_t bytes, FxServiceReply *reply) {
    FxServiceRequest q = {0};
    memset(reply, 0, sizeof *reply);
    q.arg[2] = op; q.bytes = bytes;
    if (data && bytes <= sizeof q.data) memcpy(q.data, data, bytes);
    return fx_z63_h265_rate_service.shared(FX_RESOURCE_CALL, owner, token, &q, reply);
}
static FxResult grade_op(FxPlatformOwner *owner, uint32_t op, const void *data,
                         uint32_t bytes, FxServiceReply *reply) {
    FxServiceRequest q = {0};
    memset(reply, 0, sizeof *reply);
    q.bytes = bytes;
    if (data && bytes <= sizeof q.data) memcpy(q.data, data, bytes);
    return fx_z63_prores_grade_service.call(owner, op, &q, reply);
}
static void menu_during_busy(void) {
    FxServiceReply a;
    assert(!fx_z63_video_menu_rate(23u, 6u, 1u));
    assert(!fx_z63_video_menu_grade(23u, 6u, 1u));
    assert(rate_call(&menu_owner, 7u, RWHQ_OP_STATUS, 0, 0, &a) == FX_BUSY);
    assert(grade_op(&menu_owner, PRORES_GRADE_STATUS, 0, 0, &a) == FX_BUSY);
}
static void test_grade_reservation(const RwprPolicyRecord *policy) {
    const FxZ63ModuleService *rate = &fx_z63_h265_rate_service;
    const uint32_t choices[] = {100u, 60u};
    FxServiceReply a;
    int ticket = 0, nested = 0;
    assert(rate->shared(FX_RESOURCE_ATTACH, &menu_owner, 7u, 0, 0) == FX_OK);
    assert(rate_call(&menu_owner, 7u, VIDEO_MENU_BIND, choices, sizeof choices, &a) == FX_OK);
    assert(fx_z63_video_menu_rate(23u, 6u, 1u));
    assert(grade_op(&menu_owner, VIDEO_MENU_BIND, policy, sizeof *policy, &a) == FX_OK);
    /* A refused pick must stop before Nikon publishes linked exposure settings. */
    assert(field == 0u);
    for (field = 1u; field <= 3u; ++field) {
        uint32_t before = field;
        assert(!fx_z63_video_grade_begin(&ticket));
        assert(field == before);
    }
    for (field = 4u; field <= 5u; ++field) {
        assert(fx_z63_video_grade_begin(&ticket));
        fx_z63_video_grade_end(&ticket);
    }
    field = 0u;
    deny_field = 1;
    assert(!fx_z63_video_grade_begin(&ticket));
    deny_field = 0;
    assert(fx_z63_video_grade_begin(&ticket));
    assert(!fx_z63_video_grade_begin(&nested));
    assert(!fx_z63_video_grade_reserved(23u, 6u, RWPR_422, &nested));
    fx_z63_video_grade_end(&nested);
    menu_during_busy(); /* direct menu entries, STATUS and wrong release cannot steal it */
    assert(!fx_z63_video_grade_reserved(23u, 7u, RWPR_LT, &ticket));
    on_view = menu_during_busy; /* reentry from the writer's own precheck */
    assert(fx_z63_video_grade_reserved(23u, 6u, RWPR_LT, &ticket) == FX_VIDEO_MENU_COMMITTED && !on_view);
    fx_z63_video_grade_end(&ticket);
    assert(!fx_z63_video_grade_reserved(23u, 6u, RWPR_422, &ticket));
    assert(grade_op(&menu_owner, PRORES_GRADE_STATUS, 0, 0, &a) == FX_OK);
    assert(a.value[2] == RWPR_LT + 1u && a.value[3] == VIDEO_MENU_SYNC_V1);
    assert(rate_call(&menu_owner, 7u, RWHQ_OP_STATUS, 0, 0, &a) == FX_OK && a.value[2] == 2u);
    RwhqStatus h;
    memcpy(&h, a.data, sizeof h);
    assert(h.percent == 60u);
    ProresGradeSet old = {.grade=RWPR_422};
    memcpy(old.policy, policy, sizeof *policy);
    assert(grade_op(&menu_owner, PRORES_GRADE_SET, &old, sizeof old, &a) == FX_STALE);

    /* A detached owner and an interrupted shutdown must drain without another tick. */
    assert(fx_z63_video_grade_begin(&ticket));
    assert(rate->shared(FX_RESOURCE_DETACH, &menu_owner, 7u, 0, 0) == FX_OK);
    fx_z63_video_grade_end(&ticket);
    assert(rate->shared(FX_RESOURCE_ATTACH, &next_owner, 8u, 0, 0) == FX_OK);
    assert(fx_z63_video_grade_begin(&ticket));
    on_view = fx_z63_rewrite_shutdown;
    assert(!fx_z63_video_grade_reserved(23u, 6u, RWPR_422, &ticket) && !on_view);
    fx_z63_video_grade_end(&ticket);
    assert(rwpr_writer_state().grade == RWPR_HQ);
    assert(rate->shared(FX_RESOURCE_ATTACH, &menu_owner, 7u, 0, 0) == FX_STATE);
    fx_z63_rewrite_resume();
    assert(rate->shared(FX_RESOURCE_ATTACH, &menu_owner, 7u, 0, 0) == FX_OK);
    assert(rate->shared(FX_RESOURCE_DETACH, &menu_owner, 7u, 0, 0) == FX_OK);
    assert(grade_op(&next_owner, VIDEO_MENU_BIND, policy, sizeof *policy, &a) == FX_OK);
    assert(fx_z63_video_menu_grade(23u, 7u, RWPR_422));
    fx_z63_prores_grade_service.stop();
}
static void test_menu_binding(void) {
    const FxZ63ModuleService *rate = &fx_z63_h265_rate_service;
    const uint32_t choices[] = {100u, 60u, 45u};
    FxServiceReply a;
    RwhqStatus status;
    table[49] = (RwhqRow){.valid=1, .width_bits=(3840u << 16) | 10u, .height=2160u,
                          .fps_num=30000u, .fps_den=1001u, .bps=225000000u};
    assert(fx_z63_video_menu_rate(23u, 6u, 1u)); /* old module: event fallback */
    assert(fx_z63_video_menu_grade(23u, 6u, 1u));
    assert(rate->shared(FX_RESOURCE_ATTACH, &menu_owner, 7u, 0, 0) == FX_OK);
    assert(rate_call(&menu_owner, 8u, VIDEO_MENU_BIND, choices, sizeof choices, &a) == FX_STALE);
    assert(rate_call(0, 7u, VIDEO_MENU_BIND, choices, sizeof choices, &a) == FX_STALE);
    assert(rate_call(&menu_owner, 7u, VIDEO_MENU_BIND, choices, 0, &a) == FX_ARGUMENT);
    assert(rate_call(&menu_owner, 7u, VIDEO_MENU_BIND, choices, 3, &a) == FX_ARGUMENT);
    uint32_t bad[] = {100u, 60u, 60u};
    assert(rate_call(&menu_owner, 7u, VIDEO_MENU_BIND, bad, sizeof bad, &a) == FX_ARGUMENT);
    assert(rate_call(&menu_owner, 7u, VIDEO_MENU_BIND, choices, sizeof choices, &a) == FX_OK && !a.bytes);
    assert(rate_call(&next_owner, 7u, VIDEO_MENU_BIND, choices, sizeof choices, &a) == FX_STATE);
    assert(!fx_z63_video_menu_rate(23u, 7u, 1u));
    assert(!fx_z63_video_menu_rate(24u, 6u, 1u));
    assert(!fx_z63_video_menu_rate(23u, 6u, 3u));
    assert(rate_call(&next_owner, 7u, RWHQ_OP_STATUS, 0, 0, &a) == FX_OK);
    assert(a.value[2] == 0u && a.value[3] == VIDEO_MENU_SYNC_V1);
    assert(fx_z63_video_menu_rate(23u, 6u, 1u));
    assert(rate_call(&menu_owner, 7u, RWHQ_OP_STATUS, 0, 0, &a) == FX_OK);
    memcpy(&status, a.data, sizeof status);
    assert(a.value[2] == 2u && a.value[3] == VIDEO_MENU_SYNC_V1 && status.percent == 60u);
    RwhqRequest stale = {sizeof stale, RWHQ_VERSION, status.revision, 45u, RWHQ_FORMATS_ALL, 0u};
    assert(rate_call(&menu_owner, 7u, RWHQ_OP_SET, &stale, sizeof stale, &a) == FX_STALE);
    on_view = menu_during_busy;
    assert(rate_call(&menu_owner, 7u, RWHQ_OP_STATUS, 0, 0, &a) == FX_OK && !on_view);
    fx_z63_recording_begin(); /* immediate click -> next take, no WLM tick */
    copy_check(RWHQ_FW_ENCODER_CALL_RETURN, 135000000u);
    assert(!fx_z63_video_menu_rate(23u, 6u, 2u));
    fx_z63_recording_stopped();
    master = 0;
    assert(!fx_z63_video_menu_rate(23u, 6u, 2u));
    master = 1;
    assert(rate->shared(FX_RESOURCE_DETACH, &menu_owner, 7u, 0, 0) == FX_OK);
    assert(fx_z63_video_menu_rate(23u, 6u, 1u)); /* legacy fallback after detach */
    assert(rate->shared(FX_RESOURCE_ATTACH, &next_owner, 8u, 0, 0) == FX_OK);
    assert(rate_call(&menu_owner, 7u, VIDEO_MENU_BIND, choices, sizeof choices, &a) == FX_STALE);
    assert(rate_call(&next_owner, 8u, VIDEO_MENU_BIND, choices, sizeof choices, &a) == FX_OK);
    assert(!fx_z63_video_menu_rate(23u, 6u, 1u));
    assert(fx_z63_video_menu_rate(23u, 7u, 2u));
    assert(rate->shared(FX_RESOURCE_DETACH, &next_owner, 8u, 0, 0) == FX_OK);

    RwprPolicyRecord p = {0};
    p.magic = RWPR_POLICY_MAGIC; p.version = RWPR_POLICY_VERSION;
    p.bytes = sizeof p; p.grades = 15u;
    const char *names[4] = {"Apple ProRes 422 HQ", "Apple ProRes 422", "Apple ProRes 422 LT", "Apple ProRes 422 Proxy"};
    const uint32_t weights[4] = {57932u, 38620u, 26886u, 11941u};
    const char tags[4] = {'h', 'n', 's', 'o'};
    for (unsigned i=0; i<4; ++i) {
        p.row[i].encoder_value=i; memcpy(p.row[i].format, "apc", 3); p.row[i].format[3]=tags[i];
        p.row[i].rate_weight=weights[i]; size_t n=strlen(names[i]);
        p.row[i].compressor[0]=(uint8_t)n; memcpy(p.row[i].compressor+1,names[i],n);
    }
    p.check=rwpr_crc32(&p, offsetof(RwprPolicyRecord, check));
    assert(grade_op(0, VIDEO_MENU_BIND, &p, sizeof p, &a) == FX_STALE);
    assert(grade_op(&menu_owner, VIDEO_MENU_BIND, &p, sizeof p - 1u, &a) == FX_ARGUMENT);
    RwprPolicyRecord broken=p; broken.check ^= 1u;
    assert(grade_op(&menu_owner, VIDEO_MENU_BIND, &broken, sizeof broken, &a) == FX_ARGUMENT);
    assert(!fx_z63_video_grade_binding());
    assert(grade_op(&menu_owner, VIDEO_MENU_BIND, &p, sizeof p, &a) == FX_OK && !a.bytes);
    /* HQ on the stock row wins even before the first extra option exists. */
    uint64_t lease = fx_z63_video_grade_binding();
    assert(lease == ((UINT64_C(6) << 32) | 23u));
    int ticket = 0;
    assert(fx_z63_video_grade_begin(&ticket));
    assert(fx_z63_video_grade_reserved((uint32_t)lease, (uint32_t)(lease >> 32),
                                       RWPR_HQ, &ticket) == FX_VIDEO_MENU_COMMITTED);
    fx_z63_video_grade_end(&ticket);
    ProresGradeSet restore = {.grade = RWPR_PROXY};
    memcpy(restore.policy, &p, sizeof p);
    assert(grade_op(&menu_owner, PRORES_GRADE_SET, &restore, sizeof restore, &a) == FX_STALE);
    assert(grade_op(&menu_owner, PRORES_GRADE_STATUS, 0, 0, &a) == FX_OK);
    assert(a.value[2] == 1u && rwpr_writer_state().grade == RWPR_HQ);
    assert(grade_op(&next_owner, VIDEO_MENU_BIND, &p, sizeof p, &a) == FX_STATE);
    assert(!fx_z63_video_menu_grade(23u, 7u, RWPR_422));
    assert(!fx_z63_video_menu_grade(23u, 6u, 4u));
    assert(fx_z63_video_menu_grade(23u, 6u, RWPR_422));
    assert(grade_op(&menu_owner, PRORES_GRADE_STATUS, 0, 0, &a) == FX_OK);
    assert(a.value[2] == 2u && a.value[3] == VIDEO_MENU_SYNC_V1);
    ProresGradeSet later = {.grade = RWPR_LT}; memcpy(later.policy, &p, sizeof p);
    assert(grade_op(&menu_owner, PRORES_GRADE_SET, &later, sizeof later, &a) == FX_STALE);
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_422); /* immediate take, no WLM tick */
    assert(!fx_z63_video_menu_grade(23u, 6u, RWPR_LT));
    fx_z63_recording_stopped();
    master = 0;
    assert(!fx_z63_video_menu_grade(23u, 6u, RWPR_LT));
    master = 1;
    fx_z63_prores_grade_service.stop();
    assert(fx_z63_video_menu_grade(23u, 6u, RWPR_LT)); /* unbound legacy fallback */
    assert(grade_op(&next_owner, VIDEO_MENU_BIND, &p, sizeof p, &a) == FX_OK);
    assert(!fx_z63_video_menu_grade(23u, 6u, RWPR_LT));
    assert(fx_z63_video_menu_grade(23u, 7u, RWPR_LT));
    fx_z63_prores_grade_service.stop();
    assert(!fx_z63_video_grade_binding());
    test_grade_reservation(&p);
}
#endif

static void test_playback_fourcc(void) {
    uint8_t sample[] = {0xff, 'a', 'p', 'c', 0, 0xee};
    assert(rwpr_playback_fourcc(NULL) == 0u);
    for (uint32_t last = 0; last < 256u; ++last) {
        sample[4] = (uint8_t)last;
        const uint32_t expected = last == 'n' || last == 's' || last == 'o' ? 'h' : last;
        assert(rwpr_playback_fourcc(sample + 1) == (0x61706300u | expected));
        assert(sample[4] == last && sample[0] == 0xff && sample[5] == 0xee);
    }
    assert(rwpr_playback_fourcc((const uint8_t *)"aprh") == 0x61707268u);
    assert(rwpr_playback_fourcc((const uint8_t *)"hvc1") == 0x68766331u);
    assert(rwpr_playback_fourcc((const uint8_t *)"avc1") == 0x61766331u);
    assert(rwpr_playback_fourcc((const uint8_t *)"NRAW") == 0x4e524157u);
}

int main(void) {
    test_playback_fourcc();
#ifdef MENU_TEST
    test_menu_binding();
    return 0;
#endif
    test_recording();
    test_stock_observation();
#ifdef SIMULATED_WRITER
    test_copy_history();
    test_rate_reopen();
    test_rate();
    test_display_rate_scale();
#endif
    assert(rwpr_on_describe(0x6000u) == 0u && calls == 1u);
    assert(rwpr_format_is(description.data_format, RWPR_HQ));
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    ProresGradeStatus grade;
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_STATUS, &q, &a) == FX_OK);
    assert(a.bytes == sizeof grade);
    memcpy(&grade, a.data, sizeof grade);
    assert(!grade.active && grade.grade == RWPR_HQ);
#ifndef SIMULATED_WRITER
    assert(!grade.ready && grade.reason == 3u && grade.reason == FX_CAPABILITY);
#endif
    RwprPolicyRecord p = {.magic = RWPR_POLICY_MAGIC, .version = RWPR_POLICY_VERSION,
        .bytes = sizeof p, .grades = 3u, .row = {
            {0u, {'a','p','c','h'}, 3u, "\x02HQ"}, {1u, {'a','p','c','n'}, 2u, "\x03" "422"}}};
    p.check = rwpr_crc32(&p, offsetof(RwprPolicyRecord, check));
    RwprPolicyRecord swapped = p;
    swapped.row[RWPR_422].encoder_value = RWPR_LT;
    swapped.check = rwpr_crc32(&swapped, offsetof(RwprPolicyRecord, check));
    assert(rwpr_writer_enable(&swapped, RWPR_422) == FX_ARGUMENT);
    ProresGradeSet set = {.grade = RWPR_422};
    memcpy(set.policy, &p, sizeof p);
    q.bytes = sizeof set;
    memcpy(q.data, &set, sizeof set);
    FxResult result = fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a);
    assert(a.bytes == sizeof grade);
    memcpy(&grade, a.data, sizeof grade);
#ifdef SIMULATED_WRITER
    assert(result == FX_OK && grade.ready && grade.active && !grade.reason);
    field = 6u;
    assert(rwpr_writer_precheck() == FX_INTEGRITY);
    field = 0u;
    ready = 0;
    assert(rwpr_writer_precheck() != FX_OK);
    ready = 1;
    rec_start = Z63_REC_START_STOCK;
    assert(rwpr_writer_precheck() != FX_OK);
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_HQ);
    fx_z63_recording_stopped();
    rec_start = rec_stop;
    assert(!rwpr_writer_state().active);
    fx_z63_prores_grade_service.stop();
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    assert(start_grade(0u) == RWPR_HQ);  /* idle */
    fx_z63_recording_begin();
    assert(start_grade(4u) == 4u);       /* ProRes RAW */
    master = 0;
    assert(start_grade(0u) == RWPR_HQ);
    master = 1;
    assert(start_grade(0u) == RWPR_HQ);
    fx_z63_recording_stopped();
    fx_z63_prores_grade_service.stop();
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    fx_z63_recording_begin();
    const uint32_t take = fx_z63_recording_session();
    fx_z63_recording_opened(take, 2);
    expect_take(take, FX_Z63_RECORDING_PREPARE);
    encoder_copy = start_grade(0u);
    assert(encoder_copy == RWPR_422);
    dispatched_grade = RWPR_422;
    fx_z63_recording_task_reply(1, 1, 2);
    expect_take(take, FX_Z63_RECORDING_ACTIVE);
    assert(rwpr_on_describe(0x6000u) == 0u && calls == 2u);
    assert(rwpr_format_is(description.data_format, RWPR_422) && description.height[0] == 14u);
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_BUSY);
    assert(rwpr_current_rate(220u) == 220u); /* no unverified capacity adjustment */
    /* Remaining-time display rate follows the confirmed recording grade (422: 38620/57932). */
    assert(rwpr_display_rate(100000000u) == (uint64_t)rwpr_scale_rate(100000000u, 2u, 3u));
    assert(rwpr_display_rate(100000000u) > 66000000u && rwpr_display_rate(100000000u) < 67000000u);
    assert(fx_z63_recording_stopping() == take);
    unsigned closing_views = views;
    assert(rwpr_display_rate(100000000u) == (uint64_t)rwpr_scale_rate(100000000u, 2u, 3u));
    assert(views == closing_views);
    encoder_copy = dispatched_grade = 0u;
    describe_result = 8u; /* stock size warning after a complete description */
    assert(rwpr_on_describe(0x6000u) == 8u && rwpr_format_is(description.data_format, RWPR_422));
    describe_result = 0u;
    fx_z63_recording_finish(take);
    assert(rwpr_on_describe(0x6000u) == 0u && rwpr_format_is(description.data_format, RWPR_HQ));
    assert(rwpr_writer_state().active && !field);
    fx_z63_recording_begin();
    assert(rwpr_on_describe(0x6000u) == 0u && calls == 5u);
    assert(rwpr_format_is(description.data_format, RWPR_HQ));
    assert(start_grade(0u) == RWPR_422);
    stop_at = RWPR_START_RESUME;
    assert(start_grade(0u) == RWPR_HQ);
    assert(!stop_at && fx_z63_recording_phase() == FX_Z63_RECORDING_FINISHING);
    assert(start_grade(0u) == RWPR_HQ);
    fx_z63_prores_grade_service.stop();
    fx_z63_recording_stopped();
    fx_z63_recording_begin();   /* no service tick between recordings */
    assert(start_grade(0u) == RWPR_HQ);
    fx_z63_recording_stopped();
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_422);
    encoder_copy = RWPR_HQ;
    assert(rwpr_on_describe(0x6000u) == 0u && calls == 6u);
    assert(rwpr_display_rate(80000000u) == 80000000u);  /* Lost encoder grade. */
    assert(rwpr_format_is(description.data_format, RWPR_HQ) && rwpr_writer_precheck() == FX_STATE);
    fx_z63_recording_stopped();
    fx_z63_prores_grade_service.stop();
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    fx_z63_recording_begin();
    encoder_copy = start_grade(0u);
    assert(encoder_copy == RWPR_422);
    assert(rwpr_on_describe(0x6000u) == 0u); /* copied, but dispatch still has HQ */
    assert(rwpr_format_is(description.data_format, RWPR_HQ) && rwpr_writer_precheck() == FX_STATE);
    fx_z63_recording_stopped();
    fx_z63_prores_grade_service.stop();
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    fx_z63_recording_begin();
    encoder_copy = start_grade(0u);
    dispatched_grade = RWPR_422;
    describe_result = 3u;
    assert(rwpr_on_describe(0x6000u) == 3u && rwpr_format_is(description.data_format, RWPR_HQ));
    assert(rwpr_writer_precheck() == FX_STATE);
    describe_result = 0u;
    field = 4u; /* another stock writer owns the field before rollback */
    fx_z63_recording_stopped();
    fx_z63_prores_grade_service.stop();
    assert(field == 4u);
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    fx_z63_recording_begin();
    encoder_copy = start_grade(0u);
    deny_buffer = 1u;
    assert(rwpr_on_describe(0x6000u) == 0u && calls == 9u);
    assert(rwpr_format_is(description.data_format, RWPR_HQ) && rwpr_writer_precheck() == FX_STATE);
    deny_buffer = 0u;
    fx_z63_recording_stopped();
    fx_z63_prores_grade_service.stop();
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    fx_z63_recording_begin();
    encoder_copy = start_grade(0u);
    assert(encoder_copy == RWPR_422);
    deny_copy = 1u;
    assert(rwpr_on_describe(0x6000u) == 0u && rwpr_format_is(description.data_format, RWPR_HQ));
    deny_copy = 0u;
    assert(rwpr_writer_precheck() == FX_STATE);
    fx_z63_recording_stopped();
    deny_field = 1u;
    fx_z63_prores_grade_service.stop();
    assert(field == RWPR_422 && !rwpr_writer_state().ready);
    deny_field = 0u;
    for (int i = 0; i < 3; ++i) fx_z63_rewrite_tick();
    assert(!field && rwpr_writer_state().ready && !rwpr_writer_state().active);
    assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    /* Display-only idle estimate scales for each non-HQ grade; rwpr_current_rate stays stock. */
    {
        uint32_t grades[3] = {RWPR_422, RWPR_LT, RWPR_PROXY};
        uint32_t weights[3] = {38620u, 26886u, 11941u};
        ProresGradeSet gs;
        for (int gi = 0; gi < 3; ++gi) {
            RwprPolicyRecord gp;
            memset(&gp, 0, sizeof gp);
            gp.magic = RWPR_POLICY_MAGIC;
            gp.version = RWPR_POLICY_VERSION;
            gp.bytes = sizeof gp;
            gp.grades = 0xFu;
            const char *names[4] = {"Apple ProRes 422 HQ", "Apple ProRes 422", "Apple ProRes 422 LT", "Apple ProRes 422 Proxy"};
            const uint32_t weights_in[4] = {57932u, 38620u, 26886u, 11941u};
            const char tags[4] = {'h', 'n', 's', 'o'};
            for (int k = 0; k < 4; ++k) {
                gp.row[k].encoder_value = (uint32_t)k;
                gp.row[k].format[0] = 'a'; gp.row[k].format[1] = 'p'; gp.row[k].format[2] = 'c'; gp.row[k].format[3] = tags[k];
                gp.row[k].rate_weight = weights_in[k];
                uint8_t len = 0;
                while (names[k][len]) { gp.row[k].compressor[len + 1u] = (uint8_t)names[k][len]; ++len; }
                gp.row[k].compressor[0] = len;
            }
            gp.check = rwpr_crc32(&gp, offsetof(RwprPolicyRecord, check));
            gs = (ProresGradeSet){.grade = grades[gi]};
            memcpy(gs.policy, &gp, sizeof gp);
            q.bytes = sizeof gs;
            memcpy(q.data, &gs, sizeof gs);
            assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
            uint64_t exp = (uint64_t)rwpr_scale_rate(80000000u, weights[gi], 57932u);
            /* Returning to live view must not walk firmware routes, look at
             * encoder memory or verify the MOV template on every redraw. */
            unsigned before_display = views;
            for (unsigned redraw = 0; redraw < 256; ++redraw)
                assert(rwpr_display_rate(80000000u) == exp);
            assert(views == before_display);
            master = 0;
            assert(rwpr_display_rate(80000000u) == 80000000u);
            master = 1;
            ready = 0;
            assert(rwpr_display_rate(80000000u) == 80000000u);
            ready = 1;
            assert(rwpr_display_rate(80000000u) < 80000000u);
            assert(rwpr_current_rate(80000000u) == 80000000u);
            assert(rwpr_display_rate(0u) == 0u);
            /* A periodic integrity failure must revoke the preview snapshot. */
            deny_field = 1u;
            assert(!rwpr_writer_state().active);
            deny_field = 0u;
            assert(rwpr_display_rate(80000000u) == 80000000u);
            /* Switch to HQ returns stock. */
            gs.grade = RWPR_HQ;
            memcpy(q.data, &gs, sizeof gs);
            assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
            before_display = views;
            assert(rwpr_display_rate(80000000u) == 80000000u);
            assert(views == before_display);
        }
        gs.grade = RWPR_422;
        memcpy(q.data, &gs, sizeof gs);
        assert(fx_z63_prores_grade_service.call(0, PRORES_GRADE_SET, &q, &a) == FX_OK);
    }
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_422);
    fx_z63_rewrite_shutdown();
    fx_z63_recording_stopped();
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_HQ);
#else
    assert(result == FX_CAPABILITY && !grade.ready && !grade.active && grade.grade == RWPR_HQ);
    assert(grade.reason == FX_CAPABILITY);
    const FxZ63ModuleService *rate = &fx_z63_h265_rate_service;
    assert(rate->shared(FX_RESOURCE_ATTACH, 0, 7u, 0, 0) == FX_OK);
    q.bytes = 0u;
    assert(rate->shared(FX_RESOURCE_CALL, 0, 7u, &q, &a) == FX_OK);
    RwhqStatus h;
    assert(a.bytes == sizeof h);
    memcpy(&h, a.data, sizeof h);
    assert(!h.available && !h.writable && h.percent == 100u && h.blocked_by == RWHQ_REASON_UNVERIFIED);
    assert(h.unverified == (RWHQ_UNVERIFIED_SESSION | RWHQ_UNVERIFIED_RATE_USERS |
                            RWHQ_UNVERIFIED_RATE_CLASS | RWHQ_UNVERIFIED_IDLE_ROWS));
    RwhqRequest request = {sizeof request, RWHQ_VERSION, h.revision, 45u, RWHQ_FORMATS_ALL, 0u};
    q.arg[2] = RWHQ_OP_SET;
    q.bytes = sizeof request;
    memcpy(q.data, &request, sizeof request);
    assert(rate->shared(FX_RESOURCE_CALL, 0, 7u, &q, &a) == FX_CAPABILITY);
    fx_z63_recording_begin();
    assert(start_grade(0u) == RWPR_HQ);
    assert(rate->shared(FX_RESOURCE_DETACH, 0, 7u, 0, 0) == FX_OK);
#endif
    return 0;
}
'''


class VideoRatesTest(unittest.TestCase):
    def run_host(self, *flags):
        clang = shutil.which('clang')
        if not clang:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'rates.exe'
            subprocess.run([
                clang, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', *flags,
                *(f'-I{p}' for p in (ROOT / 'include', MS, MS / 'port_abi', H265, PRORES)),
                ROOT / 'src/memory.c', MS / 'recording_state.c', MS / 'rewrite_port.c', MS / 'video_rates.c',
                *H265.glob('*.c'), *PRORES.glob('*.c'), '-x', 'c', '-', '-o', exe,
            ], input=HARNESS, text=True, check=True, timeout=60)
            subprocess.run([exe], check=True, timeout=15)

    def test_menu_binding_and_immediate_recording(self):
        self.run_host('-DSIMULATED_WRITER', '-DMENU_TEST',
                      f'-DRWPR_TEMPLATE_CRC32={zlib.crc32(bytes(86))}u')

    def test_unverified_build_stays_stock(self):
        self.run_host(*('-D' + fact for fact in LOCKED_FACTS))

    def test_unverified_classes_keep_original_floors(self):
        self.run_host('-DSIMULATED_WRITER', '-DRWHQ_FACT_RATE_CLASS_VERIFIED=0',
                      f'-DRWPR_TEMPLATE_CRC32={zlib.crc32(bytes(86))}u')

    def test_default_recording_window(self):
        self.run_host('-DSIMULATED_WRITER',
                      f'-DRWPR_TEMPLATE_CRC32={zlib.crc32(bytes(86))}u')


if __name__ == '__main__':
    unittest.main()





