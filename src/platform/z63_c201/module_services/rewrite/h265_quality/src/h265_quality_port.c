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
    uint32_t epoch, session, result, percent, row, width, height, bits, fps_num, fps_den, stock_bps, target_bps;
} Seen;
#define SEEN_WORDS (sizeof(Seen) / sizeof(uint32_t))
RW_PUBLISHER(SeenCell, SEEN_WORDS);

/* The worker may not run between PREPARE and IDLE. Publish a bounded
 * series of observations independently of current STATUS. Its writers
 * already hold seen_busy and never wait, allocate or touch the card. */
typedef struct { uint32_t ordinal; RwhqCopy row; } CopyEntry;
#define COPY_WORDS (sizeof(CopyEntry) / sizeof(uint32_t))
RW_PUBLISHER(CopyCell, COPY_WORDS);
static CopyCell history[RWHQ_COPIES_MAX];
static _Atomic uint32_t copy_count;
/* High word: attachment/setting generation. Low word: contended publications
 * since attach. A late handler must never charge a different owner. */
static _Atomic uint64_t copy_scope;
static RwhqState state;
static SeenCell last_seen;
static _Atomic uint32_t seen_busy, seen_epoch;

/* Service calls are serialized. A lost contact on a stock task also advances the revision. */
static struct {
    _Atomic uint64_t lease;      /* the stock task samples only while attached */
    uint64_t leaving;            /* detached, but its setting is still in use */
    _Atomic uint32_t revision;
    uint32_t last_failure;
} service;

/* ---- Handler, runs on stock tasks ---- */

/* Invalidate before a new encoder copy, even one we cannot report. A reset
 * must also defeat a publisher that is still working on the previous copy. */
static void forget_last_row(void) {
    atomic_fetch_add(&copy_scope, UINT64_C(1) << 32);
    atomic_fetch_add(&seen_epoch, 1u);
}

static void record_copy(const Seen *s, uint32_t phase) {
    const uint32_t n = atomic_load_explicit(&copy_count, memory_order_relaxed) + 1u;
    if (UNVERIFIED) return;
    if (!n || !service.lease) return;
    CopyEntry entry = {n, {s->session, phase, s->percent, s->row, s->result, s->width,
                          s->height, s->bits, s->fps_num, s->fps_den, s->stock_bps, s->target_bps}};
    CopyCell *slot = &history[(n - 1u) % RWHQ_COPIES_MAX];
    uint32_t words[COPY_WORDS];
    __builtin_memcpy(words, &entry, sizeof entry);
    rw_publish_words(&slot->serial, &slot->slot[0][0], COPY_WORDS, words);
    atomic_store_explicit(&copy_count, n, memory_order_release);
}

static void remember(const Seen *seen, uint32_t phase, uint32_t generation) {
    uint32_t words[SEEN_WORDS];
    if (atomic_exchange_explicit(&seen_busy, 1u, memory_order_acquire)) {
        uint64_t scope = atomic_load(&copy_scope);
        if ((scope >> 32) == generation && (uint32_t)scope != UINT32_MAX)
            (void)atomic_compare_exchange_strong(&copy_scope, &scope, scope + 1u);
        return;
    }
    if (seen->epoch == atomic_load(&seen_epoch)) {
        __builtin_memcpy(words, seen, sizeof(words));
        rw_publish_words(&last_seen.serial, &last_seen.slot[0][0], SEEN_WORDS, words);
    }
    /* Nested lookups invalidate current STATUS but cannot erase a completed
     * encoder copy. Detach, route loss and edits invalidate both. */
    if ((atomic_load(&copy_scope) >> 32) == generation) record_copy(seen, phase);
    atomic_store_explicit(&seen_busy, 0u, memory_order_release);
}

static uint32_t keep_class(uint32_t stock, uint32_t target) {
    /* Equality is on the high side. Preserve both classifications, even when crossing both limits. */
    if (rwhq_rate_crosses(stock, target, RWHQ_FW_CLASS_LIMIT_FRAME)) target = RWHQ_FW_CLASS_LIMIT_FRAME;
    if (rwhq_rate_crosses(stock, target, RWHQ_FW_CLASS_LIMIT_REGISTER)) target = RWHQ_FW_CLASS_LIMIT_REGISTER;
    return target;
}

/* Permit a class transition only for the known high-rate C2.01 families.
 * The other rows are already below both thresholds. No preset list lives
 * here. Restrict crossings to the replayed range (at least one fifth). */
static int known_transition(const RwhqRow *r, uint32_t percent) {
    if (percent < 20u || r->unknown18 != 1u) return 0;
    const uint32_t fps = r->fps_num / 1000u, width = r->width_bits >> 16;
    const int ten = (r->width_bits & 0xffffu) == 10u;
    if (r->fps_num != 1000u * fps ||
        r->fps_den != (fps == 25u || fps == 50u || fps == 100u || fps == 200u ? 1000u : 1001u))
        return 0;
    /* Keep the companion fields as exact checks, without changing them. */
    const uint32_t group = fps >= 200u ? 2u : 1u;
    const uint32_t interval = (fps == 200u || fps == 100u) ? 48u :
                              fps == 50u ? 24u : fps / (group * 2u);
    if (r->unknown14 != (group << 16 | interval)) return 0;
    uint32_t bps, profile = 2u;
    if (width == 5376u) {
        bps = fps >= 50u ? (ten ? 480000000u : 440000000u) : (ten ? 400000000u : 350000000u);
    } else if (width == 3840u && fps >= 100u) {
        bps = ten ? 480000000u : 440000000u;
    } else if ((width == 3840u && (fps == 50u || fps == 60u)) || (width == 1920u && fps >= 200u)) {
        bps = ten ? 400000000u : 360000000u;
        if (width == 3840u) profile = 1u;
    } else return 0;
    return r->bps == bps && r->unknown20 == profile;
}

/* A single target calculation for the submitted row and the UI estimate.
 * The original table, queries, playback and allocation never use this helper. */
static uint32_t encoder_target(const RwhqRow *row, uint32_t percent, uint32_t formats, uint32_t *target) {
    uint32_t result = rwhq_row_target(row, percent, formats, target);
    if (result == RWHQ_ROW_SCALED && row->bps >= RWHQ_FW_CLASS_LIMIT_REGISTER &&
        (CLASS_UNVERIFIED || !known_transition(row, percent))) {
        *target = keep_class(row->bps, *target);
        if (*target == row->bps) result = RWHQ_ROW_KEEPS_CLASS;
    }
    return result;
}

static int table_row(const void *from, uint32_t *row) {
    const uintptr_t table = (uintptr_t)rw_at(RWHQ_FW_TABLE, RWHQ_FW_ROWS * RWHQ_FW_ROW_BYTES);
    const uintptr_t offset = (uintptr_t)from - table;
    if (offset >= RWHQ_FW_ROWS * RWHQ_FW_ROW_BYTES || offset % RWHQ_FW_ROW_BYTES) return 0;
    *row = (uint32_t)(offset / RWHQ_FW_ROW_BYTES);
    return *row >= RWHQ_FW_FIRST_H265_ROW;
}

static void next_revision(void) {
    if (atomic_fetch_add(&service.revision, 1u) == UINT32_MAX) atomic_fetch_add(&service.revision, 1u);
}

static uint32_t contact_failure(void) {
    if (!fx_z63_service_master_allowed() || !video_recorder_ready() || !rwhq_port_hook_installed())
        return RWHQ_REASON_NO_HOOK;
    if (rw_read32(RWHQ_FW_BUFFER_CALL) != RWHQ_FW_BUFFER_CALL_WORD ||
        rw_read32(RWHQ_FW_ENCODER_CALL) != RWHQ_FW_ENCODER_CALL_WORD ||
        rw_read32(RWHQ_FW_PREFLIGHT_LOAD) != RWHQ_FW_PREFLIGHT_LOAD_WORD ||
        rw_read32(RWHQ_FW_CONFIG_LOAD) != RWHQ_FW_CONFIG_LOAD_WORD ||
        rw_read32(RWHQ_FW_CHANNEL_COPY) != RWHQ_FW_CHANNEL_COPY_WORD ||
        (RWHQ_FACT_RATE_CLASS_VERIFIED &&
         (rw_read32(RWHQ_FW_FRAME_COMPARE) != RWHQ_FW_FRAME_COMPARE_WORD ||
          rw_read32(RWHQ_FW_FRAME_SELECT) != RWHQ_FW_FRAME_SELECT_WORD ||
          rw_read32(RWHQ_FW_BUFFER_RATE_LOAD) != RWHQ_FW_BUFFER_RATE_LOAD_WORD ||
          rw_read32(RWHQ_FW_BUFFER_SELECT) != RWHQ_FW_BUFFER_SELECT_WORD))) return RWHQ_REASON_CONTENT;
    return RWHQ_REASON_NONE;
}

/* A lost route must not leave a dormant setting which revives on the next take. */
static uint32_t check_contact(void) {
    const uint32_t reason = contact_failure();
    if (reason) {
        forget_last_row();
        if (!UNVERIFIED && (atomic_fetch_and(&state, ~RWHQ_STATE_SETTING) & RWHQ_STATE_SETTING)) next_revision();
    }
    return reason;
}

void rwhq_recheck(void) {
    if ((!UNVERIFIED && (atomic_load(&state) & RWHQ_STATE_SETTING)) ||
        (RWHQ_FACT_ROW_COPY_VERIFIED && service.lease && fx_z63_recording_preset_session())) (void)check_contact();
}

/* Keep the snapshot stack frame off the unobserved stock path. */
static __attribute__((noinline)) void *copy_encoder_row(void *to, const void *from, uint64_t bytes) {
    const uint32_t session = fx_z63_recording_preset_session();
    if (!session) return stock_memory_copy(to, from, bytes);
    const uint32_t generation = (uint32_t)(atomic_load(&copy_scope) >> 32);
    Seen seen = { .session = session, .epoch = atomic_fetch_add(&seen_epoch, 1u) + 1u };
    void *const result = stock_memory_copy(to, from, bytes);
    if (check_contact() || bytes != sizeof(RwhqRow) || !table_row(from, &seen.row)) return result;

    /* The source identifies the slot. Only the completed stock copy is evidence
     * of what this caller received. Observing it never authorizes a write. */
    RwhqRow row;
    __builtin_memcpy(&row, to, sizeof row);
    if (!row.bps || session != fx_z63_recording_preset_session()) return result;
    const uint32_t setting = UNVERIFIED ? 0u : rwhq_state_use(&state, session);
    if (!setting && (!service.lease || (atomic_load(&state) & RWHQ_STATE_CLOSED))) return result;
    seen.percent = setting ? rwhq_setting_percent(setting) : RWHQ_PERCENT_STOCK;
    const uint32_t formats = setting ? rwhq_setting_formats(setting) : RWHQ_FORMATS_ALL;
    seen.result = encoder_target(&row, seen.percent, formats, &seen.target_bps);
    if (seen.result == RWHQ_ROW_UNKNOWN_FORMAT) return result;
    const FxZ63RecordingSnapshot observed = fx_z63_recording_snapshot();
    if (session != observed.session ||
        (observed.phase != FX_Z63_RECORDING_PREPARE && observed.phase != FX_Z63_RECORDING_ACTIVE) ||
        (!UNVERIFIED && setting != rwhq_state_look(atomic_load(&state), session))) return result;
    if (!UNVERIFIED && setting && seen.result == RWHQ_ROW_SCALED)
        __builtin_memcpy((uint8_t *)to + RWHQ_FW_RATE_OFFSET, &seen.target_bps, sizeof(seen.target_bps));
    seen.width = row.width_bits >> 16;
    seen.bits = row.width_bits & 0xFFFFu;
    seen.height = row.height;
    seen.fps_num = row.fps_num;
    seen.fps_den = row.fps_den;
    seen.stock_bps = row.bps;
    remember(&seen, observed.phase, generation);
    return result;
}

/* Only the remaining-time display passes its byte rate here. */
uint32_t rwhq_scale_display_bps(const RwhqRow *row, uint32_t stock_byte_rate, uint32_t percent,
                               uint32_t formats) {
    uint32_t target;
    if (!row || !stock_byte_rate || encoder_target(row, percent, formats, &target) != RWHQ_ROW_SCALED)
        return stock_byte_rate;
    return target >> 3;
}

typedef void *(*RowSelectorFn)(const uint32_t *, RwhqRow *);
static __attribute__((noinline)) uint32_t display_rate_inner(uint32_t stock_byte_rate, uint32_t w0, uint32_t w1, uint32_t w3) {
    /* 0x40D08C50 builds {kind_flag, bit_flag, size, fps} on the stack for 0x402FFDCC. */
    if (w3 > 2u || w0 > 4u || w1 > 11u) return stock_byte_rate;
    const uint32_t session = fx_z63_recording_preset_session();
    const uint32_t word = atomic_load_explicit(&state, memory_order_acquire);
    const uint32_t setting = rwhq_state_look(word, session);
    if (!setting || (word & RWHQ_STATE_CLOSED)) return stock_byte_rate;
    const uint32_t req[4] = { w3 ? 1u : 0u, w3 == 2u ? 1u : 0u, w0, w1 };
    RwhqRow row;
    ((RowSelectorFn)(uintptr_t)RWHQ_FW_CAPACITY_SELECTOR)(req, &row);
    return rwhq_scale_display_bps(&row, stock_byte_rate, rwhq_setting_percent(setting),
                                  rwhq_setting_formats(setting));
}

uint32_t rwhq_display_rate(uint32_t stock_byte_rate, uint32_t w0, uint32_t w1, uint32_t w3) {
    /* Once the BL at 0x40D07664 is branched to our gate it no longer holds the stock
     * instruction word; require the route to be ours instead of matching stock. */
    if (UNVERIFIED || contact_failure() ||
        fw_route(RWHQ_FW_DISPLAY_CALL, RWHQ_FW_DISPLAY_CALL_WORD) != FW_ROUTE_READY) return stock_byte_rate;
    if (!stock_byte_rate) return stock_byte_rate;
    return display_rate_inner(stock_byte_rate, w0, w1, w3);
}

void *rwhq_copy_row_for(void *to, const void *from, uint64_t bytes, uint64_t return_address) {
    if (RWHQ_FACT_ROW_COPY_VERIFIED && return_address == RWHQ_FW_ENCODER_CALL_RETURN &&
        (service.lease || (!UNVERIFIED && (atomic_load(&state) & RWHQ_STATE_SETTING))))
        return copy_encoder_row(to, from, bytes);
    return stock_memory_copy(to, from, bytes);
}

void *rwhq_copy_row(void *to, const void *from, uint64_t bytes) {
    return rwhq_copy_row_for(to, from, bytes, (uint64_t)(uintptr_t)__builtin_return_address(0));
}

/* ---- Service ---- */

uint32_t rwhq_copy_contention(void) {
    return (uint32_t)atomic_load(&copy_scope);
}

uint32_t rwhq_copy_count(void) {
    return atomic_load_explicit(&copy_count, memory_order_acquire);
}

FxResult rwhq_copies(uint64_t lease, uint32_t after, RwhqCopies *out) {
    if (!out) return FX_ARGUMENT;
    if (!lease || lease != service.lease) return FX_STATE;
    const uint32_t next = rwhq_copy_count();
    if (after > next) return FX_STALE;
    const uint32_t pending = next - after;
    const uint32_t count = pending > RWHQ_COPIES_MAX ? RWHQ_COPIES_MAX : pending;
    *out = (RwhqCopies){.version=RWHQ_COPIES_VERSION, .next=next,
                        .count=count, .skipped=pending-count};
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t n = next - count + i + 1u;
        const CopyCell *slot = &history[(n - 1u) % RWHQ_COPIES_MAX];
        uint32_t words[COPY_WORDS];
        CopyEntry entry;
        if (!rw_snapshot_words(&slot->serial, &slot->slot[0][0], COPY_WORDS, words)) return FX_BUSY;
        __builtin_memcpy(&entry, words, sizeof entry);
        if (entry.ordinal != n) return FX_BUSY; /* wrapped during read, retry without advancing */
        out->rows[i] = entry.row;
    }
    return FX_OK;
}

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
    if (blocked == RWHQ_REASON_UNVERIFIED) rwhq_recheck();
    const uint32_t session = rwhq_port_recording_session();
    const int in_way = blocked == RWHQ_REASON_NONE || blocked == RWHQ_REASON_RECORDING;
    const uint32_t setting = in_way ? rwhq_state_look(word, session) : 0u;
    uint32_t words[SEEN_WORDS];
    Seen seen = { 0 };
    if (rw_snapshot_words(&last_seen.serial, &last_seen.slot[0][0], SEEN_WORDS, words))
        __builtin_memcpy(&seen, words, sizeof(seen));
    const int matches = setting ? seen.percent == rwhq_setting_percent(setting) :
                        seen.result == RWHQ_ROW_FULL_RATE && seen.percent == RWHQ_PERCENT_STOCK &&
                        (in_way || blocked == RWHQ_REASON_UNVERIFIED);
    if (!matches || !service.lease || !session || seen.session != session ||
        seen.epoch != atomic_load(&seen_epoch) || session != fx_z63_recording_preset_session()) seen = (Seen){0};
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
    if (atomic_load(&state) & RWHQ_STATE_CLOSED) return FX_STATE;
    if (service.lease || still_leaving()) return FX_BUSY;
    if (atomic_exchange_explicit(&seen_busy, 1u, memory_order_acquire)) return FX_BUSY;
    forget_last_row();
    atomic_fetch_and(&copy_scope, UINT64_C(0xffffffff00000000));
    atomic_store_explicit(&copy_count, 0u, memory_order_release);
    service.lease = lease;
    atomic_store_explicit(&seen_busy, 0u, memory_order_release);
    return FX_OK;
}

FxResult rwhq_detach(uint64_t lease) {
    if (!lease || (lease != service.lease && lease != service.leaving)) return FX_STATE;
    if (lease == service.lease) {
        rwhq_state_end(&state, RWHQ_STATE_LEAVING);
        next_revision();
        service.lease = 0u;
        forget_last_row();
        service.leaving = lease;
    }
    return still_leaving() ? FX_BUSY : FX_OK;
}

void rwhq_shutdown(void) {
    rwhq_state_end(&state, RWHQ_STATE_LEAVING | RWHQ_STATE_CLOSED);
    forget_last_row();
}

void rwhq_resume(void) {
    /* A prior lease must still drain. This never reinstalls its setting. */
    atomic_fetch_and_explicit(&state, ~RWHQ_STATE_CLOSED, memory_order_acq_rel);
}
