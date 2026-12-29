/* camera.video.quality v2 and camera.video.prores v1 on Z6III C2.01. */
#include "services.h"
#include "rewrite_port.h"
#include "recording_state.h"
#include "port_video_rates.h"
#include "h265_quality_port.h"
#include "prores_grades_port.h"
#include "prores_grades_writer.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

_Static_assert(H265_RATE_VERSION == RWHQ_VERSION && sizeof H265_RATE_NAME == sizeof RWHQ_BINDING, "H.265 service");
_Static_assert(sizeof(RwprPolicyRecord) == PRORES_GRADE_POLICY_BYTES && sizeof(RwhqStatus) <= FX_SERVICE_BYTES, "messages");

_Static_assert(sizeof(RwhqCopies) <= FX_SERVICE_BYTES, "rate history reply");
/* The setter can publish dependent settings which a pair rollback cannot undo.
 * Reserve before touching stock. Contenders never wait or replace the holder. */
static _Atomic uintptr_t busy;
static int claim(uintptr_t holder, uintptr_t next)
{
    return atomic_compare_exchange_strong(&busy, &holder, next);
}
static int enter(void) { return claim(0u, 1u); }
static void leave(void) { atomic_store_explicit(&busy, 0u, memory_order_release); }

static _Atomic uint64_t rate_user, rate_closing;
static _Atomic uint32_t rate_revoke;
static _Atomic uint32_t grade_closing;
static uint32_t grade_reason;
static _Atomic uint64_t grade_binding;

uint64_t fx_z63_video_grade_binding(void)
{
    return atomic_load(&grade_closing) ? 0u : atomic_load(&grade_binding);
}

/* Optional, lease-scoped policies supplied by the module. The native callback
 * commits under the same short lock as SET. It never waits for a WLM tick,
 * reads a file, or changes a recording already being prepared. */
typedef struct {
    uint32_t owner, generation, picked;
} MenuOwner;
static MenuOwner rate_menu, grade_menu;
static uint32_t rates[16], rate_count;
static RwprPolicyRecord grades;

static int menu_owner(const MenuOwner *m, uint32_t owner, uint32_t generation)
{
    return m->owner && m->owner == owner && m->generation == generation;
}

static void menu_status(const MenuOwner *m, const FxPlatformOwner *owner, FxServiceReply *a)
{
    a->value[2] = a->value[3] = 0u;
    if (!owner || !owner->owner) return;
    a->value[3] = VIDEO_MENU_SYNC_V1;
    if (menu_owner(m, owner->owner, owner->generation)) a->value[2] = m->picked;
}

static FxResult bind_rates(const FxPlatformOwner *owner, uint64_t token, const FxServiceRequest *q)
{
    if (!owner || !owner->owner || !token || atomic_load(&rate_user) != token) return FX_STALE;
    if (rate_menu.owner) return FX_STATE;
    if (!q->bytes || q->bytes > sizeof rates || q->bytes % sizeof rates[0]) return FX_ARGUMENT;
    const uint32_t n = q->bytes / sizeof rates[0];
    memcpy(rates, q->data, q->bytes);
    if (rates[0] != RWHQ_PERCENT_STOCK) return FX_ARGUMENT;
    for (uint32_t i = 1u; i < n; ++i)
        if (rates[i] < RWHQ_PERCENT_MIN || rates[i] >= rates[i - 1u]) return FX_ARGUMENT;
    rate_count = n;
    rate_menu = (MenuOwner){owner->owner, owner->generation, 0u};
    return FX_OK;
}

static FxResult bind_grades(const FxPlatformOwner *owner, const FxServiceRequest *q)
{
    if (!owner || !owner->owner) return FX_STALE;
    if (grade_menu.owner) return FX_STATE;
    if (atomic_load(&grade_closing)) return FX_BUSY;
    if (q->bytes != sizeof grades) return FX_ARGUMENT;
    memcpy(&grades, q->data, sizeof grades);
    if (!rwpr_policy_valid(&grades)) return FX_ARGUMENT;
    for (uint32_t i = 0u; i < RWPR_GRADES; ++i)
        if (!rwpr_policy_offers(&grades, i) || grades.row[i].encoder_value != i) return FX_ARGUMENT;
    grade_menu = (MenuOwner){owner->owner, owner->generation, 0u};
    atomic_store(&grade_binding, ((uint64_t)owner->generation << 32) | owner->owner);
    return FX_OK;
}

int fx_z63_video_menu_rate(uint32_t owner, uint32_t generation, uint32_t index)
{
    if (!enter()) return 0;
    const uint64_t lease = atomic_load(&rate_user);
    int ok = !rate_menu.owner; /* Older modules consume the normal menu event. */
    if (menu_owner(&rate_menu, owner, generation) && index < rate_count &&
        lease && !atomic_load(&rate_revoke) && !atomic_load(&rate_closing) &&
        fx_z63_service_master_allowed() && fx_z63_recording_phase() == FX_Z63_RECORDING_IDLE) {
        RwhqStatus state;
        if (rwhq_call(lease, RWHQ_OP_STATUS, NULL, 0u, &state) == FX_OK && state.writable) {
            const RwhqRequest q = {sizeof q, RWHQ_VERSION, state.revision, rates[index], RWHQ_FORMATS_ALL, 0u};
            ok = rwhq_call(lease, index ? RWHQ_OP_SET : RWHQ_OP_CLEAR, index ? &q : NULL,
                           index ? sizeof q : 0u, &state) == FX_OK && state.percent == rates[index];
            if (ok) { rate_menu.picked = index + 1u; ok = FX_VIDEO_MENU_COMMITTED; }
        }
    }
    leave();
    return ok;
}

static int commit_grade(uint32_t owner, uint32_t generation, uint32_t grade)
{
    int ok = !grade_menu.owner;
    if (menu_owner(&grade_menu, owner, generation) && grade < RWPR_GRADES &&
        !atomic_load(&grade_closing) && fx_z63_service_master_allowed() &&
        fx_z63_recording_phase() == FX_Z63_RECORDING_IDLE) {
        ok = rwpr_writer_enable(&grades, grade) == FX_OK;
        if (ok) {
            grade_menu.picked = grade + 1u;
            ok = FX_VIDEO_MENU_COMMITTED;
            grade_reason = 0u;
        }
    }
    return ok;
}

int fx_z63_video_menu_grade(uint32_t owner, uint32_t generation, uint32_t grade)
{
    if (!enter()) return 0;
    int ok = commit_grade(owner, generation, grade);
    leave();
    return ok;
}

int fx_z63_video_grade_reserved(uint32_t owner, uint32_t generation, uint32_t grade, const void *ticket)
{
    uintptr_t key = (uintptr_t)ticket;
    if (key <= 1u || !claim(key, 1u)) return 0;
    int ok = commit_grade(owner, generation, grade);
    atomic_store_explicit(&busy, key, memory_order_release);
    return atomic_load(&grade_closing) ? FX_VIDEO_MENU_REFUSED : ok;
}

/* A detached selection can outlive its take until the next idle service tick. */
int rwpr_port_can_start(void)
{
    return fx_z63_recording_preset_session() && !atomic_load_explicit(&grade_closing, memory_order_acquire) &&
           fx_z63_service_master_allowed();
}

static void finish_closing(void)
{
    /* Stop-all can interrupt ATTACH. Revoke under the service lock even
     * when the old module never gets a chance to close its binding. */
    if (atomic_exchange_explicit(&rate_revoke, 0u, memory_order_acq_rel)) {
        const uint64_t old = atomic_exchange(&rate_user, 0u);
        if (old) atomic_store(&rate_closing, old);
    }
    uint64_t lease = atomic_load_explicit(&rate_closing, memory_order_acquire);
    if (lease) rate_menu = (MenuOwner){0};
    if (lease && rwhq_detach(lease) != FX_BUSY)
        (void)atomic_compare_exchange_strong(&rate_closing, &lease, 0u);
    if (atomic_load_explicit(&grade_closing, memory_order_acquire)) {
        atomic_store(&grade_binding, 0u);
        grade_menu = (MenuOwner){0};
        if (rwpr_writer_disable() != FX_BUSY) {
            atomic_store_explicit(&grade_closing, 0u, memory_order_release);
            grade_reason = 0u;
        }
    }
}
static void try_closing(void) { if (enter()) { finish_closing(); leave(); } }

void fx_z63_video_grade_end(const void *ticket)
{
    if ((uintptr_t)ticket <= 1u || !claim((uintptr_t)ticket, 0u)) return;
    /* Stop/detach can run inside the setter. There may be no next tick. */
    if (atomic_load(&grade_closing) || atomic_load(&rate_closing) || atomic_load(&rate_revoke))
        try_closing();
}

int fx_z63_video_grade_begin(const void *ticket)
{
    if ((uintptr_t)ticket <= 1u || !claim(0u, (uintptr_t)ticket)) return 0;
    /* Stock may also publish an aperture change. A known refusal must
     * precede its setter. Still validate ownership again at commit. */
    if ((!grade_menu.owner || (fx_z63_service_master_allowed() &&
            fx_z63_recording_phase() == FX_Z63_RECORDING_IDLE &&
            rwpr_writer_field_state() != RWPR_FIELD_FOREIGN)) &&
        !atomic_load(&grade_closing)) return 1;
    fx_z63_video_grade_end(ticket);
    return 0;
}

static FxResult rate(uint32_t op, FxPlatformOwner *owner, uint64_t token, const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        uint64_t mine = token;
        if (atomic_compare_exchange_strong(&rate_user, &mine, 0u)) {
            atomic_store_explicit(&rate_closing, token, memory_order_release);
            try_closing();
        }
        return FX_OK;
    }
    if (!enter()) return FX_BUSY;
    FxResult result;
    finish_closing();
    if (op == FX_RESOURCE_ATTACH) {
        result = atomic_load(&rate_user) == token ? FX_OK : rwhq_attach(token);
        if (result == FX_OK) atomic_store(&rate_user, token);
    } else if (q->arg[2] == VIDEO_MENU_BIND) {
        a->bytes = 0u;
        result = bind_rates(owner, token, q);
    } else if (q->arg[2] == RWHQ_OP_COPIES) {
        uint32_t after;
        RwhqCopies recent;
        result = FX_ARGUMENT;
        a->bytes = 0u;
        if (q->bytes == sizeof after) {
            memcpy(&after, q->data, sizeof after);
            result = rwhq_copies(token, after, &recent);
            if (result == FX_OK) {
                memcpy(a->data, &recent, sizeof recent);
                a->bytes = sizeof recent;
                a->value[2] = rwhq_copy_contention();
            }
        }
    } else {
        RwhqStatus status;
        if (q->arg[2] == RWHQ_OP_SET && rate_menu.picked) {
            leave();
            return FX_STALE; /* A late startup restore cannot replace a confirmed click. */
        }
        a->value[0] = a->value[1] = 0u;
        result = q->bytes > FX_SERVICE_BYTES ? FX_ARGUMENT
                                             : rwhq_call(token, (uint32_t)q->arg[2], q->data, q->bytes, &status);
        if (q->bytes <= FX_SERVICE_BYTES) {
            memcpy(a->data, &status, sizeof status);
            a->bytes = (uint32_t)sizeof status;
            if (result == FX_OK && q->arg[2] == RWHQ_OP_CLEAR) rate_menu.picked = 0u;
            if (result == FX_OK && q->arg[2] == RWHQ_OP_STATUS && status.available) {
                menu_status(&rate_menu, owner, a);
                a->value[0] = RWHQ_COPIES_VERSION;
                a->value[1] = rwhq_copy_count();
            }
        }
    }
    leave();
    return result;
}
const FxZ63ModuleService fx_z63_h265_rate_service = {.shared = rate};

static FxResult grade_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    FxResult result = FX_OK;
    ProresGradeSet set;
    RwprPolicyRecord policy;
    if (op != VIDEO_MENU_BIND && (op > PRORES_GRADE_SET ||
        q->bytes != (op == PRORES_GRADE_SET ? sizeof set : 0u))) return FX_ARGUMENT;
    if (!enter()) return FX_BUSY;
    finish_closing();
    if (op == VIDEO_MENU_BIND) {
        a->bytes = 0u;
        result = bind_grades(owner, q);
        leave();
        return result;
    }
    if (op == PRORES_GRADE_SET) {
        memcpy(&set, q->data, sizeof set);
        if (set.grade && grade_menu.picked) {
            leave();
            return FX_STALE;
        }
        memcpy(&policy, set.policy, sizeof policy);
        result = set.reserved ? FX_ARGUMENT : atomic_load(&grade_closing) ? FX_BUSY : rwpr_writer_enable(&policy, set.grade);
        if (result == FX_OK && !set.grade) grade_menu.picked = 0u;
        if (result != FX_BUSY && result != FX_ARGUMENT) grade_reason = (uint32_t)result;
    }
    const RwprWriterState state = rwpr_writer_state();
    if (state.ready && result == FX_OK) grade_reason = 0u;
    if (!state.ready && !grade_reason) grade_reason = (uint32_t)rwpr_writer_precheck();
    const FxZ63RecordingSnapshot take = fx_z63_recording_snapshot();
    const ProresGradeStatus status = {
        .grade = state.grade, .ready = state.ready, .active = state.active,
        .reason = grade_reason, .recording = take.phase, .recordings = take.session
    };
    if (op == PRORES_GRADE_STATUS && state.ready) menu_status(&grade_menu, owner, a);
    memcpy(a->data, &status, sizeof status);
    a->bytes = (uint32_t)sizeof status;
    leave();
    return result;
}
static void grade_stop(void)
{
    atomic_store_explicit(&grade_closing, 1u, memory_order_release);
    try_closing();
}
const FxZ63ModuleService fx_z63_prores_grade_service = {.call = grade_call, .stop = grade_stop};

void fx_z63_rewrite_tick(void)
{
    static uint32_t turn;
    if (++turn % 3u) return;
    if (enter()) {
        finish_closing();
        rwhq_recheck();
        (void)rwpr_writer_state();
        leave();
    }
}

void fx_z63_rewrite_shutdown(void)
{
    rwhq_shutdown();
    atomic_store_explicit(&rate_revoke, 1u, memory_order_release);
    grade_stop();
}

void fx_z63_rewrite_resume(void)
{
    rwhq_resume();
    try_closing();
}
