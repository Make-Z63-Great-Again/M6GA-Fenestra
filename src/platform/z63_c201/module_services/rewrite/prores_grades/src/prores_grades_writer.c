#if defined(__aarch64__) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC target("no-outline-atomics")   /* the Port has no libgcc helpers */
#endif
#include "port_opengate.h"
#include "video_color_ready.h"
#include "recording_state.h"
#include "prores_grades_writer.h"
#include "../../common/rw_publish.h"
#include "prores_grades_description.h"
#include "prores_grades_firmware.h"
#include "prores_grades_port.h"
#include "prores_grades_rate.h"
#include "firmware.h"
#include "ms_addrs.h"

#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
#pragma weak fx_z63_opengate_prores_container
#endif

/* Open Gate wraps the one stock call even when non-HQ grades are locked. */
static uint32_t stock_prores422_describe(uint64_t object) {
#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
    if (!fx_z63_opengate_prores_container) return 0u;
#endif
    return (uint32_t)fx_z63_opengate_prores_container(object, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
}

#ifndef RWPR_ADDRESS_OF               /* host tests use made-up camera addresses */
#define RWPR_ADDRESS_OF(function) ((uint64_t)(uintptr_t)&(function))
#endif

/* One grade with everything needed to use it. All zero = stock HQ. */
typedef struct {
    uint32_t grade, hq_weight;
    uint32_t start;                   /* recordings only: number of the encoder start, not 0 */
    uint32_t session;                 /* a later take needs its own encoder confirmation */
    RwprPolicyRow row;
} RwprChoice;
#define CHOICE_WORDS 15u
typedef union { RwprChoice choice; uint32_t word[CHOICE_WORDS]; } ChoiceWords;
_Static_assert(sizeof(RwprChoice) == CHOICE_WORDS * 4u, "published as whole words");

RW_PUBLISHER(ChoiceCell, CHOICE_WORDS);
static ChoiceCell selection;          /* written by the service layer */
static ChoiceCell recording;          /* written by the start handler */

enum { VERDICT_PENDING = 1u, VERDICT_KEPT = 2u, VERDICT_LOST = 3u };
#define VERDICT_SLOTS 4u
/* start << 2 | VERDICT_*. One slot per recent start: a description task may still
 * hold the previous segment while the next one is being started. */
static _Atomic uint32_t verdict[VERDICT_SLOTS];
static _Atomic uint32_t starts;       /* encoder starts that asked for a non-HQ grade */
static _Atomic uint32_t restoring;    /* the service layer may be writing the encoder field */
static _Atomic uint32_t field_value;  /* what we left in the encoder field, 0 = nothing */
static _Atomic uint32_t failed;       /* file and encoder may have disagreed: stay on stock */

static void publish(ChoiceCell *cell, const RwprChoice *choice) {
    ChoiceWords w = {.choice = *choice};
    rw_publish_words(&cell->serial, &cell->slot[0][0], CHOICE_WORDS, w.word);
}
/* Nothing readable counts as stock HQ. */
static void snapshot(const ChoiceCell *cell, RwprChoice *out) {
    ChoiceWords w;
    *out = rw_snapshot_words(&cell->serial, &cell->slot[0][0], CHOICE_WORDS, w.word) ? w.choice : (RwprChoice){0};
}
static bool idle(void) { return rwpr_port_recording_phase() == RWPR_PHASE_IDLE; }
static uint32_t tag(uint32_t start, uint32_t v) { return start << 2 | v; }
static _Atomic uint32_t *verdict_of(const RwprChoice *choice) { return &verdict[choice->start % VERDICT_SLOTS]; }
static bool verdict_is(const RwprChoice *choice, uint32_t v) {
    return atomic_load_explicit(verdict_of(choice), memory_order_acquire) == tag(choice->start, v);
}

/* ---- stock content ---- */

/* A recording changed at only one of the two ends would be mislabelled, so both
 * hooks must be in place, and the stock code around them must be the known one. */
static bool image_as_expected(void) {
    return fw_route(RWPR_START_SITE, RWPR_START_WORD) == FW_ROUTE_READY &&
           rw_read32(RWPR_START_RESUME) == RWPR_START_RESUME_WORD &&
           rw_read32(RWPR_COPY_CALL) == RWPR_COPY_CALL_WORD &&
           rw_read32(RWPR_GRADE_LOAD) == RWPR_GRADE_LOAD_WORD &&
           rw_read32(RWPR_DISPATCH_CALL) == RWPR_DISPATCH_CALL_WORD &&
           fw_route(RWPR_DESCRIBE_CALL, Z63_RWPR_DESCRIBE_STOCK) == FW_ROUTE_READY &&
           rw_read32(RWPR_DESCRIBE_FUNCTION) == RWPR_DESCRIBE_ENTRY_WORD &&
           rwpr_crc32(rw_at(RWPR_TEMPLATE, sizeof(RwprVideoDescription)), sizeof(RwprVideoDescription)) ==
               RWPR_TEMPLATE_CRC32;
}

/* ---- encoder grade field ---- */

RwprFieldState rwpr_writer_field_state(void) {
    if (!RWPR_WRITER_FACTS_VERIFIED) return RWPR_FIELD_STOCK;
    if (!fw_view(RWPR_ENCODER_GRADE_FIELD, sizeof(uint32_t))) return RWPR_FIELD_FOREIGN;
    uint32_t now = rw_read32(RWPR_ENCODER_GRADE_FIELD);
    if (now == RWPR_ENCODER_GRADE_STOCK || now == 4u || now == 5u) return RWPR_FIELD_STOCK;
    return now == atomic_load_explicit(&field_value, memory_order_acquire) ? RWPR_FIELD_OWN : RWPR_FIELD_FOREIGN;
}
/* May files of this recording carry its grade? The first call per recording
 * decides: our value must be in the copy the encoder works from. All later calls,
 * from any task, get the same answer, also after the encoder has cleared it. */
static bool encoder_kept_grade(const RwprChoice *choice) {
    uint32_t v = atomic_load_explicit(verdict_of(choice), memory_order_acquire);
    if (v == tag(choice->start, VERDICT_PENDING)) {
        const volatile uint8_t *dispatch = fw_view(RWPR_DISPATCH_GRADE, 1u);
        bool kept = dispatch && *dispatch == choice->row.encoder_value &&
                    fw_view(RWPR_ENCODER_GRADE_COPY, sizeof(uint32_t)) &&
                    rw_read32(RWPR_ENCODER_GRADE_COPY) == choice->row.encoder_value;
        uint32_t decided = tag(choice->start, kept ? VERDICT_KEPT : VERDICT_LOST);
        if (atomic_compare_exchange_strong(verdict_of(choice), &v, decided)) {
            v = decided;
            if (!kept) atomic_store(&failed, 1u);
        }
    }
    return v == tag(choice->start, VERDICT_KEPT);
}

/* Puts the encoder field back while idle, and leaves a value alone that stock code
 * has written since. A recording may start on another core at any moment and its
 * value must not be cleared: either we see its `starts` step and write nothing,
 * or it sees `restoring` and records stock HQ. */
static void put_field_back(void) {
    if (!atomic_load(&field_value)) return;
    uint32_t before = atomic_load(&starts);
    atomic_store(&restoring, 1u);
    if (idle() && atomic_load(&starts) == before) {
        uint32_t ours = atomic_load(&field_value);
        if (ours) {
            if (!fw_view(RWPR_ENCODER_GRADE_FIELD, sizeof ours) || !fw_writable(RWPR_ENCODER_GRADE_FIELD, sizeof ours)) {
                atomic_store(&failed, 1u);
                atomic_store(&restoring, 0u);
                return;
            }
            _Atomic uint32_t *field = rw_at(RWPR_ENCODER_GRADE_FIELD, sizeof ours);
            (void)atomic_compare_exchange_strong(field, &ours, RWPR_ENCODER_GRADE_STOCK);
        }
        atomic_store(&field_value, 0u);
    }
    atomic_store(&restoring, 0u);
}

/* ---- lease layer ---- */

FxResult rwpr_writer_precheck(void) {
    if (!RWPR_WRITER_FACTS_VERIFIED || !fx_z63_service_master_allowed() || !video_recorder_ready())
        return FX_CAPABILITY;
    if (!image_as_expected() || !fw_writable(RWPR_ENCODER_GRADE_FIELD, sizeof(uint32_t)) ||
        !fw_view(RWPR_DISPATCH_GRADE, 1u) ||
        !fw_view(RWPR_ENCODER_GRADE_COPY, sizeof(uint32_t)) || rwpr_writer_field_state() == RWPR_FIELD_FOREIGN)
        return FX_INTEGRITY;
    return atomic_load(&failed) ? FX_STATE : FX_OK;
}

FxResult rwpr_writer_enable(const RwprPolicyRecord *policy, uint32_t grade) {
    if (!rwpr_policy_valid(policy) || !rwpr_policy_offers(policy, grade) ||
        policy->row[grade].encoder_value != grade) return FX_ARGUMENT;
    if (grade == RWPR_HQ) return rwpr_writer_disable();
    if (!idle()) return FX_BUSY;
    FxResult r = rwpr_writer_precheck();
    if (r != FX_OK) return r;
    RwprChoice choice = {.grade = grade, .hq_weight = policy->row[RWPR_HQ].rate_weight, .row = policy->row[grade]};
    publish(&selection, &choice);
    return FX_OK;
}

FxResult rwpr_writer_disable(void) {
    if (!idle()) return FX_BUSY;
    RwprChoice now;
    snapshot(&selection, &now);
    if (now.grade != RWPR_HQ) publish(&selection, &(RwprChoice){0});
    /* A recording that started meanwhile keeps the grade it took. The fence pairs
     * with the one in the start handler: it sees HQ, or we see its phase. */
    atomic_thread_fence(memory_order_seq_cst);
    if (!idle()) return FX_BUSY;
    put_field_back();
    if (atomic_load(&field_value)) return FX_BUSY;
    atomic_store(&failed, 0u);
    return rwpr_writer_field_state() == RWPR_FIELD_STOCK ? FX_OK : FX_INTEGRITY;
}

RwprWriterState rwpr_writer_state(void) {
    put_field_back();
    RwprChoice selected;
    snapshot(&selection, &selected);
    bool ready = rwpr_writer_precheck() == FX_OK;
    if (!ready && selected.grade != RWPR_HQ) {
        selected = (RwprChoice){0};
        publish(&selection, &selected);
    }
    return (RwprWriterState){.ready = ready, .active = ready && selected.grade != RWPR_HQ,
                             .grade = selected.grade, .field = rwpr_writer_field_state()};
}

/* ---- stock paths ---- */

/* Stock is about to store the grade of a ProRes start: 0 is 422 HQ, 4 is RAW. */
void rwpr_on_encoder_start(RwRegs *regs) {
    if (!RWPR_WRITER_FACTS_VERIFIED) return;
    uint64_t *grade = &regs->x[RWPR_START_GRADE_REGISTER];
    bool stock_hq = (uint32_t)*grade == RWPR_ENCODER_GRADE_STOCK &&
                    regs->x[RWPR_START_FIELD_REGISTER] == RWPR_ENCODER_GRADE_FIELD;
    RwprChoice choice = {0};
    atomic_thread_fence(memory_order_seq_cst);
    const uint32_t session = fx_z63_recording_preset_session();
    if (stock_hq && session) snapshot(&selection, &choice);
    if (choice.grade != RWPR_HQ) {
        if (rwpr_writer_precheck() != FX_OK) atomic_store(&failed, 1u);
        if (atomic_load(&failed) || !rwpr_port_can_start() || session != fx_z63_recording_preset_session())
            choice = (RwprChoice){0};
    }
    if (choice.grade != RWPR_HQ) {
        choice.session = session;
        choice.start = atomic_fetch_add(&starts, 1u) + 1u;
        if (atomic_load(&restoring)) choice = (RwprChoice){0};
    }
    if (choice.grade == RWPR_HQ) {
        atomic_store(&field_value, 0u); /* the displaced store now belongs to stock */
        publish(&recording, &choice);           /* also ends the previous recording's grade */
        return;
    }
    atomic_store(&field_value, choice.row.encoder_value);
    *grade = choice.row.encoder_value;          /* stored by the displaced instruction */
    /* The verdict slot first: whoever sees the new recording finds its slot ready. */
    atomic_store_explicit(verdict_of(&choice), tag(choice.start, VERDICT_PENDING), memory_order_release);
    publish(&recording, &choice);
}

/* Replaces the call that writes the ProRes 422 description of a recording. */
uint32_t rwpr_on_describe(uint64_t object) {
    if (!RWPR_WRITER_FACTS_VERIFIED) return stock_prores422_describe(object);
    const uint32_t session = fx_z63_recording_session();
    RwprChoice choice;
    snapshot(&recording, &choice);
    if (!session || session != choice.session || choice.grade == RWPR_HQ)
        return stock_prores422_describe(object);
    uint32_t result = stock_prores422_describe(object);
    /* Only the complete stock path returns success or the final size warning. */
    if (session != fx_z63_recording_session()) return result;
    if (result != 0u && result != 8u) {
        atomic_store(&failed, 1u);
        return result;
    }
    if (!encoder_kept_grade(&choice)) return result;
    uint64_t to = rw_read64(object + RWPR_DESCRIBE_BUFFER);
    if (!fw_view(to, sizeof(RwprVideoDescription)) || !fw_writable(to, sizeof(RwprVideoDescription)) ||
        rwpr_relabel(rw_at(to, sizeof(RwprVideoDescription)), choice.row.format, choice.row.compressor) != RWPR_RELABEL_DONE) {
        atomic_store(&failed, 1u);
    } else {
        /* The stock copy already cleaned its lines before we changed the description. */
        fw_flush(to, sizeof(RwprVideoDescription));
    }
    return result;
}

uint64_t rwpr_current_rate(uint64_t stock) {
    if (!RWPR_FACT_RATE_USE_VERIFIED) return stock;
    RwprPhase phase = rwpr_port_recording_phase();
    RwprChoice choice;
    if (phase == RWPR_PHASE_RECORDING || phase == RWPR_PHASE_FINISHING) {
        snapshot(&recording, &choice);
        if (choice.session != fx_z63_recording_session() || verdict_is(&choice, VERDICT_LOST)) return stock;
    } else {
        if (rwpr_writer_precheck() != FX_OK) return stock;
        snapshot(&selection, &choice);
    }
    return choice.grade == RWPR_HQ ? stock : rwpr_scale_rate(stock, choice.row.rate_weight, choice.hq_weight);
}

static inline uint32_t choice_word(const _Atomic uint32_t *words, size_t offset) {
    return atomic_load_explicit(&words[offset / sizeof(uint32_t)], memory_order_relaxed);
}

/* This runs on the camera's capacity/preview path, up to four times for
 * one refresh. Only consume the policy already checked by enable, the
 * service tick and encoder start. No probing encoder pages or hashing MOV
 * templates here. Read just the published rate fields and reject a race. */
uint64_t rwpr_display_rate(uint64_t stock) {
    if (!stock || !RWPR_WRITER_FACTS_VERIFIED || atomic_load_explicit(&failed, memory_order_acquire))
        return stock;
    const FxZ63RecordingSnapshot take = fx_z63_recording_snapshot();
    const bool live = take.phase == FX_Z63_RECORDING_ACTIVE || take.phase == FX_Z63_RECORDING_FINISHING;
    const ChoiceCell *cell = live ? &recording : &selection;
    const uint32_t serial = atomic_load_explicit(&cell->serial, memory_order_acquire);
    if (!serial) return stock;
    const _Atomic uint32_t *words = cell->slot[serial % RW_PUBLISH_SLOTS];
    const uint32_t grade = choice_word(words, offsetof(RwprChoice, grade));
    if (!grade || grade >= RWPR_GRADES) return stock;
    const uint32_t weight = choice_word(words, offsetof(RwprChoice, row.rate_weight));
    const uint32_t hq = choice_word(words, offsetof(RwprChoice, hq_weight));
    if (live) {
        const uint32_t start = choice_word(words, offsetof(RwprChoice, start));
        if (!start || choice_word(words, offsetof(RwprChoice, session)) != take.session ||
            atomic_load_explicit(&verdict[start % VERDICT_SLOTS], memory_order_acquire) == tag(start, VERDICT_LOST))
            return stock;
    }
    atomic_thread_fence(memory_order_acquire);
    if (serial != atomic_load_explicit(&cell->serial, memory_order_relaxed) ||
        !fx_z63_app_ready() || !fx_z63_service_master_allowed()) return stock;
    const FxZ63RecordingSnapshot now = fx_z63_recording_snapshot();
    if (now.session != take.session || now.phase != take.phase ||
        atomic_load_explicit(&failed, memory_order_acquire)) return stock;
    return rwpr_scale_rate(stock, weight, hq);
}
