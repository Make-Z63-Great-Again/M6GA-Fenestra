/* H.265 rate, Port side: the row copy handler and the service behind camera.video.quality. */
#if defined(__aarch64__) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC target("no-outline-atomics")
#endif
#include "video_color_ready.h"
#include "recording_state.h"
#include "h265_quality_port.h"
#include "h265_quality_firmware.h"
#include "h265_quality_rule.h"
#include "h265_quality_state.h"
#include "../../common/rw_publish.h"
#include "ms_addrs.h"

static void *stock_memory_copy(void *to, const void *from, uint64_t bytes) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((void *(*)(void *, const void *, uint64_t))(uintptr_t)Z63_RWHQ_STOCK_MEMCPY)(to, from, bytes);
#else
    __builtin_memcpy(to, from, (size_t)bytes);
    return to;
#endif
}

#define UNVERIFIED ((RWHQ_FACT_ROW_COPY_VERIFIED ? 0u : RWHQ_UNVERIFIED_ROW_COPY) | \
                    (RWHQ_FACT_RATE_USERS_VERIFIED ? 0u : RWHQ_UNVERIFIED_RATE_USERS) | \
                    (RWHQ_FACT_SESSION_VERIFIED ? 0u : RWHQ_UNVERIFIED_SESSION))
#define CLASS_UNVERIFIED (RWHQ_FACT_RATE_CLASS_VERIFIED ? 0u : RWHQ_UNVERIFIED_RATE_CLASS)
#define IDLE_ROWS_UNVERIFIED (RWHQ_FACT_IDLE_ROWS_VERIFIED ? 0u : RWHQ_UNVERIFIED_IDLE_ROWS)

_Static_assert(sizeof(RwhqRow) == RWHQ_FW_ROW_BYTES, "row size");
_Static_assert(offsetof(RwhqRow, bps) == RWHQ_FW_RATE_OFFSET, "rate offset");

/* What the handler did last, for STATUS. */
typedef struct {
    uint32_t session, result, percent, row, width, height, bits, fps_num, fps_den, stock_bps, target_bps;
} Seen;
#define SEEN_WORDS (sizeof(Seen) / sizeof(uint32_t))
RW_PUBLISHER(SeenCell, SEEN_WORDS);

static RwhqState state;
static SeenCell last_seen;
static _Atomic uint32_t seen_busy;

/* Service calls are serialized. A lost contact on a stock task also advances the revision. */
static struct {
    uint64_t lease;              /* 0 = nobody */
    uint64_t leaving;            /* detached, but its setting is still in use */
    _Atomic uint32_t revision;
    uint32_t last_failure;
} service;

/* ---- Handler, runs on stock tasks ---- */

/* A concurrent status reset must not stall a stock task. */
static void remember(const Seen *seen) {
    uint32_t words[SEEN_WORDS];
    if (atomic_exchange_explicit(&seen_busy, 1u, memory_order_acquire)) return;
    __builtin_memcpy(words, seen, sizeof(words));
    rw_publish_words(&last_seen.serial, &last_seen.slot[0][0], SEEN_WORDS, words);
    atomic_store_explicit(&seen_busy, 0u, memory_order_release);
}

static int changes_class(uint32_t stock, uint32_t target) {
    return rwhq_rate_crosses(stock, target, RWHQ_FW_CLASS_LIMIT_FRAME) ||
           rwhq_rate_crosses(stock, target, RWHQ_FW_CLASS_LIMIT_REGISTER);
}

static int table_row(const void *from, uint32_t *row) {
    const uintptr_t table = (uintptr_t)rw_at(RWHQ_FW_TABLE, RWHQ_FW_ROWS * RWHQ_FW_ROW_BYTES);
    const uintptr_t offset = (uintptr_t)from - table;
    if (offset >= RWHQ_FW_ROWS * RWHQ_FW_ROW_BYTES || offset % RWHQ_FW_ROW_BYTES) return 0;
    *row = (uint32_t)(offset / RWHQ_FW_ROW_BYTES);
    return 1;
}

static void next_revision(void) {
    if (atomic_fetch_add(&service.revision, 1u) == UINT32_MAX) atomic_fetch_add(&service.revision, 1u);
}

static uint32_t contact_failure(void) {
    if (!fx_z63_service_master_allowed() || !video_recorder_ready() || !rwhq_port_hook_installed())
        return RWHQ_REASON_NO_HOOK;
    if (rw_read32(RWHQ_FW_BUFFER_CALL) != RWHQ_FW_BUFFER_CALL_WORD ||
        rw_read32(RWHQ_FW_ENCODER_CALL) != RWHQ_FW_ENCODER_CALL_WORD) return RWHQ_REASON_CONTENT;
    return RWHQ_REASON_NONE;
}

/* A lost route must not leave a dormant setting which revives on the next take. */
static uint32_t check_contact(void) {
    const uint32_t reason = contact_failure();
    if (reason && (atomic_fetch_and(&state, ~RWHQ_STATE_SETTING) & RWHQ_STATE_SETTING)) next_revision();
    return reason;
}

void rwhq_recheck(void) {
    if (!UNVERIFIED && (atomic_load(&state) & RWHQ_STATE_SETTING)) (void)check_contact();
}

/* `to` already holds the stock copy. The new rate is computed from the stock
 * table's own row, so reading a row many times never scales it twice. */
static void scale_copy(uint8_t *to, const void *from, uint64_t bytes) {
    const uint32_t session = fx_z63_recording_preset_session();
    if (!session || check_contact() != RWHQ_REASON_NONE || session != fx_z63_recording_preset_session()) return;
    const uint32_t setting = rwhq_state_use(&state, session);
    Seen seen = { .session = session, .result = RWHQ_ROW_NOT_FROM_TABLE, .percent = rwhq_setting_percent(setting) };
    if (!seen.percent) return;
    if (bytes == RWHQ_FW_ROW_BYTES && table_row(from, &seen.row)) {
        RwhqRow row;
        __builtin_memcpy(&row, from, sizeof(row));
        seen.result = rwhq_row_target(&row, seen.percent, rwhq_setting_formats(setting), &seen.target_bps);
        if (CLASS_UNVERIFIED && seen.result == RWHQ_ROW_SCALED && changes_class(row.bps, seen.target_bps)) {
            seen.result = RWHQ_ROW_KEEPS_CLASS;
            seen.target_bps = row.bps;
        }
        if (session != fx_z63_recording_preset_session() ||
            setting != rwhq_state_look(atomic_load(&state), session)) return;
        if (seen.result == RWHQ_ROW_SCALED)
            __builtin_memcpy(to + RWHQ_FW_RATE_OFFSET, &seen.target_bps, sizeof(seen.target_bps));
        seen.width = row.width_bits >> 16;
        seen.bits = row.width_bits & 0xFFFFu;
        seen.height = row.height;
        seen.fps_num = row.fps_num;
        seen.fps_den = row.fps_den;
        seen.stock_bps = row.bps;
    }
    remember(&seen);
}

/* Capacity queries, playback and unknown callers must never change the reported encoder row. */
void *rwhq_copy_row_for(void *to, const void *from, uint64_t bytes, uint64_t return_address) {
    void *const result = stock_memory_copy(to, from, bytes);
    if (!UNVERIFIED && return_address == RWHQ_FW_ENCODER_CALL_RETURN) scale_copy(to, from, bytes);
    return result;
}
void *rwhq_copy_row(void *to, const void *from, uint64_t bytes) {
    return rwhq_copy_row_for(to, from, bytes, (uint64_t)(uintptr_t)__builtin_return_address(0));
}

/* ---- Service ---- */

static int recording_now(void) { return rwhq_port_recording_session() != 0u; }

static uint32_t blocked_by(uint32_t word) {
    if (word & RWHQ_STATE_CLOSED) return RWHQ_REASON_SHUTDOWN;
    if (UNVERIFIED) return RWHQ_REASON_UNVERIFIED;
    const uint32_t failure = check_contact();
    if (failure) return failure;
    return recording_now() ? RWHQ_REASON_RECORDING : RWHQ_REASON_NONE;
}

static FxResult result_of(uint32_t reason) {
    switch (reason) {
    case RWHQ_REASON_NONE:         return FX_OK;
    case RWHQ_REASON_RECORDING:    return FX_BUSY;
    case RWHQ_REASON_OLD_REVISION: return FX_STALE;
    case RWHQ_REASON_BAD_RECORD:
    case RWHQ_REASON_BAD_PERCENT:
    case RWHQ_REASON_BAD_FORMATS:  return FX_ARGUMENT;
    case RWHQ_REASON_UNVERIFIED:
    case RWHQ_REASON_NO_HOOK:
    case RWHQ_REASON_CONTENT:      return FX_CAPABILITY;
    default:                       return FX_STATE;
    }
}

/* A new setting starts without the report of the old one. Skipped if a stock
 * task is reporting right now; `applied` compares the percentage anyway. */
static void forget_last_row(void) {
    const Seen none = { .result = RWHQ_ROW_NONE };
    remember(&none);
}

static uint32_t change(uint32_t setting) {
    /* Order matters: load the word, then ask whether a recording runs. */
    const uint32_t word = atomic_load_explicit(&state, memory_order_acquire);
    if (setting) {
        const uint32_t blocked = blocked_by(word);
        if (blocked) return blocked;
    } else {
        /* CLEAR only discards our own policy. It needs no working encoder route. */
        if (word & RWHQ_STATE_CLOSED) return RWHQ_REASON_SHUTDOWN;
        if (recording_now()) return RWHQ_REASON_RECORDING;
    }
    if (!rwhq_state_replace(&state, word, setting)) return RWHQ_REASON_RECORDING;
    next_revision();
    forget_last_row();
    return RWHQ_REASON_NONE;
}

static uint32_t set(const void *data, uint32_t bytes) {
    RwhqRequest q;
    if (!data || bytes != sizeof(q)) return RWHQ_REASON_BAD_RECORD;
    __builtin_memcpy(&q, data, sizeof(q));
    const uint32_t bad = rwhq_request_validate(&q, bytes);
    if (bad) return bad;
    if (q.expected_revision != service.revision) return RWHQ_REASON_OLD_REVISION;
    return change(rwhq_setting(q.percent, q.formats));
}

static void fill_status(RwhqStatus *out) {
    const uint32_t word = atomic_load_explicit(&state, memory_order_acquire);
    const uint32_t blocked = blocked_by(word);
    const uint32_t session = rwhq_port_recording_session();
    const int in_way = blocked == RWHQ_REASON_NONE || blocked == RWHQ_REASON_RECORDING;
    const uint32_t setting = in_way ? rwhq_state_look(word, session) : 0u;
    uint32_t words[SEEN_WORDS];
    Seen seen = { 0 };
    if (rw_snapshot_words(&last_seen.serial, &last_seen.slot[0][0], SEEN_WORDS, words))
        __builtin_memcpy(&seen, words, sizeof(seen));
    if (!in_way || !session || seen.session != session || seen.percent != rwhq_setting_percent(setting))
        seen = (Seen){0};
    *out = (RwhqStatus){
        .size = sizeof(*out), .version = RWHQ_VERSION, .revision = service.revision,
        .available = (uint32_t)in_way, .writable = blocked == RWHQ_REASON_NONE,
        .percent = setting ? rwhq_setting_percent(setting) : RWHQ_PERCENT_STOCK,
        .formats = rwhq_setting_formats(setting),
        .applied = seen.result == RWHQ_ROW_SCALED,
        .restoring = setting && (word & RWHQ_STATE_LEAVING),
        .blocked_by = blocked, .last_failure = service.last_failure, .unverified = UNVERIFIED | CLASS_UNVERIFIED | IDLE_ROWS_UNVERIFIED,
        .row_result = seen.result, .row = seen.row, .width = seen.width, .height = seen.height,
        .bits = seen.bits, .fps_num = seen.fps_num, .fps_den = seen.fps_den,
        .stock_bps = seen.stock_bps, .target_bps = seen.target_bps,
    };
}

FxResult rwhq_call(uint64_t lease, uint32_t operation, const void *data, uint32_t bytes, RwhqStatus *reply) {
    uint32_t reason = RWHQ_REASON_NONE;
    if (!service.revision) next_revision();
    if (!reply) return FX_ARGUMENT;
    if (!lease || lease != service.lease) reason = RWHQ_REASON_NO_LEASE;
    else if (operation == RWHQ_OP_SET) reason = set(data, bytes);
    else if (operation > RWHQ_OP_CLEAR || bytes) reason = RWHQ_REASON_BAD_RECORD;
    else if (operation == RWHQ_OP_CLEAR) reason = change(0u);
    if (reason) service.last_failure = reason;
    else if (operation != RWHQ_OP_STATUS) service.last_failure = RWHQ_REASON_NONE;
    fill_status(reply);
    return result_of(reason);
}

/* A detached owner's setting still serves the recording that began with it. */
static int still_leaving(void) {
    const uint32_t word = atomic_load_explicit(&state, memory_order_acquire);
    if (!(word & RWHQ_STATE_LEAVING) || !rwhq_state_look(word, rwhq_port_recording_session())) {
        /* No later take may inherit the setting when its 15-bit mark wraps. */
        if (word & RWHQ_STATE_LEAVING) atomic_fetch_and(&state, RWHQ_STATE_CLOSED);
        service.leaving = 0u;
    }
    return service.leaving != 0u;
}

FxResult rwhq_attach(uint64_t lease) {
    if (!lease) return FX_ARGUMENT;
    if (service.lease || still_leaving()) return FX_BUSY;
    service.lease = lease;
    return FX_OK;
}

FxResult rwhq_detach(uint64_t lease) {
    if (!lease || (lease != service.lease && lease != service.leaving)) return FX_STATE;
    if (lease == service.lease) {
        rwhq_state_end(&state, RWHQ_STATE_LEAVING);
        next_revision();
        service.lease = 0u;
        service.leaving = lease;
    }
    return still_leaving() ? FX_BUSY : FX_OK;
}

void rwhq_shutdown(void) {
    rwhq_state_end(&state, RWHQ_STATE_LEAVING | RWHQ_STATE_CLOSED);
}
