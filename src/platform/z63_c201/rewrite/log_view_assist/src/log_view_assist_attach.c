/* Connects the choice to the stock display code.
 * The full select function hands over matrix and curves together, so the choice is made there, once per
 * upload, and remembered. The matrix-only function then always follows the curves that were last handed
 * over, and the tick only has to compare the remembered choice with the present one.
 * New contents or pointers never make the camera upload again. The tick therefore changes the index it
 * remembers as "last uploaded"; a request stays due until the select function has run. */
#include "log_view_assist_firmware.h"
#include "log_view_assist_port.h"

typedef struct { const RwvaSet *set; uint32_t generation; } Choice;

static _Atomic uint32_t enabled;
static _Atomic uint32_t stopped;                     /* rwva_shutdown(): stock tables from now on */
static _Atomic(const RwvaSet *) shown_set;           /* used by the last full upload; 0 = stock */
static _Atomic uint32_t shown_generation;
static _Atomic uint32_t upload_due;                  /* requested or invalidated, not served by an upload yet */

/* Uploads asked for without the full select function running. A display path this feature does not know
 * is not made to upload at every tick for ever: after MAX_REQUESTS only every LATER_TICKS-th tick asks, so
 * that the picture still changes when the known path is back. Tick only, except for the reset. */
#define MAX_REQUESTS 20u
#define LATER_TICKS 10u
static _Atomic uint32_t requests;
static uint32_t late_ticks;
static Choice requested_for;

/* The locations the stock code reads the record pointers from. Every set has its own group, so a group
 * is only ever filled with the same values and two display tasks cannot disturb each other. For
 * user LUT records every call takes the next group, so the one before stays as it is for a slower task. */
#define OWN_SETS (RWVA_SCREENS * RWVA_LOGS)
#define USER_GROUPS 8u
static const void *_Atomic cells[OWN_SETS + USER_GROUPS][RWVA_KINDS];
static _Atomic uint32_t user_turn;

bool rwva_available(void) {
    return RWVA_FACT_FULL_SITE_VERIFIED && RWVA_FACT_SKIP_RULE_VERIFIED && RWVA_FACT_MATRIX_SITE_VERIFIED &&
           RWVA_FACT_FORCE_VERIFIED && RWVA_FACT_SCREEN_VERIFIED &&
           (RWVA_FACT_CURVE_A_VERIFIED || rwva_tables_method != 1u);
}

static Choice choose_now(void) {
    if (atomic_load_explicit(&stopped, memory_order_acquire)) return (Choice){ 0, 0u };
    if (rw_read8(RWVA_FW_INDEX_NOW) >= RWVA_FW_INDEX_COUNT) return (Choice){ 0, 0u };
    const RwvaUserLut user = rwva_port_user_lut();
    RwvaInputs in = { .scene = rwva_port_scene(), .log_type = rwva_port_log_type(),
                      .screen = rw_read32(RWVA_FW_SCREEN), .user = user.record,
                      .enabled = atomic_load_explicit(&enabled, memory_order_acquire) };
    uint32_t value = 0u;
    if (rwva_port_view_assist(&value) == FX_OK) in.view_assist = value;
    const RwvaSet *set = rwva_choose(&in);
    return (Choice){ set, set && set == user.record ? user.generation : 0u };
}
static bool same(Choice a, Choice b) { return a.set == b.set && a.generation == b.generation; }
static Choice shown(void) {
    return (Choice){ atomic_load_explicit(&shown_set, memory_order_acquire),
                     atomic_load_explicit(&shown_generation, memory_order_relaxed) };
}

static uint32_t cell_group(const RwvaSet *set) {
    for (uint32_t i = 0; i < OWN_SETS; ++i)
        if (set == &rwva_tables[i / RWVA_LOGS][i % RWVA_LOGS]) return i;
    return OWN_SETS + atomic_fetch_add_explicit(&user_turn, 1u, memory_order_relaxed) % USER_GROUPS;
}
static uint32_t last_node(uint64_t location) {
    return (*(const RwvaCurve *const *)(uintptr_t)location)->node[30];
}
/* The stock records themselves show which register is for which curve; the stock code reads them next. */
static bool curves_as_expected(const RwRegs *r) {
    return last_node(r->x[RWVA_FW_FULL_CURVE_A_REG]) < RWVA_CURVE_A_RANGE &&
           last_node(r->x[RWVA_FW_FULL_CURVE_B_REG]) >= RWVA_CURVE_A_RANGE;
}
/* The register gets the address of a cell that stores the record's address, as the stock code expects. */
static void hand_over(RwRegs *r, uint32_t reg, uint32_t group, const RwvaSet *set, uint32_t kind) {
    atomic_store_explicit(&cells[group][kind], rwva_record(set, kind), memory_order_relaxed);
    r->x[reg] = (uint64_t)(uintptr_t)&cells[group][kind];
}

void rwva_on_full_select(RwRegs *r) {
    if (!rwva_available()) return;
    atomic_store_explicit(&upload_due, 0u, memory_order_relaxed);
    const Choice c = curves_as_expected(r) ? choose_now() : (Choice){ 0, 0u };
    atomic_store_explicit(&shown_generation, c.generation, memory_order_relaxed);
    atomic_store_explicit(&shown_set, c.set, memory_order_release);
    if (!c.set) return;
    const uint32_t group = cell_group(c.set);
    hand_over(r, RWVA_FW_FULL_MATRIX_REG, group, c.set, RWVA_MATRIX);
    hand_over(r, RWVA_FW_FULL_CURVE_A_REG, group, c.set, RWVA_CURVE_A);
    hand_over(r, RWVA_FW_FULL_CURVE_B_REG, group, c.set, RWVA_CURVE_B);
}
void rwva_on_matrix_select(RwRegs *r) {
    if (!rwva_available()) return;
    const RwvaSet *set = atomic_load_explicit(&shown_set, memory_order_acquire);
    if (set) hand_over(r, RWVA_FW_MATRIX_ONLY_REG, cell_group(set), set, RWVA_MATRIX);
}

/* The stock code skips an upload while four pairs are unchanged; both upload functions look at this pair.
 * Nothing to do when it differs already: that lasts until an upload, also while the function returns early.
 * Only "last" is written: stock code just compares it, but takes "now" for a row number without a check.
 * "Last" gets 1 when "now" is 0, the smallest value that differs, in case a copy back was overlooked.
 * Set due after the write: an upload in between only costs one more. */
static bool request_upload(void) {
    const uint8_t now = rw_read8(RWVA_FW_INDEX_NOW);
    if (now >= RWVA_FW_INDEX_COUNT || rw_read8(RWVA_FW_INDEX_UPLOADED) != now) return false;
    rw_write8(RWVA_FW_INDEX_UPLOADED, (uint8_t)(now ^ 1u));
    atomic_store_explicit(&upload_due, 1u, memory_order_release);
    return true;
}
void rwva_tick(void) {
    if (!rwva_available()) return;
    const Choice want = choose_now();
    if (same(want, shown()) && !atomic_load_explicit(&upload_due, memory_order_relaxed)) {
        atomic_store_explicit(&requests, 0u, memory_order_relaxed);
        return;
    }
    if (!same(want, requested_for)) {
        requested_for = want;
        atomic_store_explicit(&requests, 0u, memory_order_relaxed);
    }
    uint32_t made = atomic_load_explicit(&requests, memory_order_relaxed);
    if (made >= MAX_REQUESTS && ++late_ticks % LATER_TICKS) return;
    /* Not a plain store: rwva_invalidate() may have started the count again meanwhile. */
    if (request_upload() && made < MAX_REQUESTS)
        atomic_compare_exchange_strong_explicit(&requests, &made, made + 1u, memory_order_relaxed, memory_order_relaxed);
}

void rwva_enable(bool on) { atomic_store_explicit(&enabled, on ? 1u : 0u, memory_order_release); }
void rwva_shutdown(void) {
    atomic_store_explicit(&stopped, 1u, memory_order_release);
    if (rwva_available() && !rwva_stock_shown()) (void)request_upload();
}
void rwva_invalidate(void) {
    atomic_store_explicit(&requests, 0u, memory_order_relaxed);
    atomic_store_explicit(&upload_due, 1u, memory_order_relaxed);
}
uint32_t rwva_query(uint32_t kind) {
    return rwva_available() && rwva_select(rwva_port_log_type(), rw_read32(RWVA_FW_SCREEN), kind) ? 1u : 0u;
}
bool rwva_stock_shown(void) { return atomic_load_explicit(&shown_set, memory_order_acquire) == 0; }
bool rwva_in_use(const RwvaSet *record) {
    return record && (record == atomic_load_explicit(&shown_set, memory_order_acquire) ||
                      (rwva_available() && !atomic_load_explicit(&stopped, memory_order_acquire) &&
                       record == rwva_port_user_lut().record));
}
