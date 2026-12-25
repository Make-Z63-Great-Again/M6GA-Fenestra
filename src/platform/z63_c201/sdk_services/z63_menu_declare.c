#include "z63_menu_declare.h"
#include "zh_font_loader.h"
#include "z63_assets.h"
#include "../fenestra_gate.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"
#include "z63_menu_ids.h"
#include "fenestra_memory.h"
#include "fenestra_boot_package.h"
#include "../../../card_boot_native.h"
#include <stdatomic.h>
#include <stddef.h>
#include "fenestra_weak.h"

FX_WEAK_DECL(int, fx_z63_fenestra_gate_feature_enabled, (const FxZ63PortState *, uint32_t));
FX_WEAK_DECL(int, fx_z63_fenestra_gate_set_feature, (FxZ63PortState *, uint32_t, int));
FX_WEAK_DECL(void, fx_z63_fenestra_gate_mark_dirty, (FxZ63PortState *));

/* Parallel mod_id table for cached offline rows (owner == 0). Kept outside
 * FxZ63Menu2Slot so sizeof(FxZ63Menu2Slot) stays 704 bytes. */
static char s_cached_mod_id[Z63_MENU2_ROWS][FX_BPKG_MENU_MOD_BYTES];
/* A cached row that was switched on: its plugin is to be loaded, or could not
 * be and comes with the next start. Set by the menu, answered by hot_load.c. */
enum { CACHED_LOAD_NONE, CACHED_LOAD_WANTED, CACHED_LOAD_FAILED };
static _Atomic uint8_t s_cached_load[Z63_MENU2_ROWS];
static _Atomic uint32_t s_update_seq[Z63_MENU2_ROWS];
/* What the camera last fetched for a row. An open page keeps drawing from
 * text_buf with that length and does not ask again. */
static struct { uint8_t length, language; } s_shown[Z63_MENU2_ROWS];

/* Text bank: 6 IDs per slot (title, help, 4 options) right after the Port's
 * own TEXT_BANK_END, followed by a shared generic dynamic-list text window
 * (FX_Z63_MENU2_LIST_MAX item labels + 2 paging labels). menu.c grows the
 * native text bank to z63_menu2_text_end() so these IDs resolve. A freed
 * slot resolves to the empty string, so a recycled slot can never show the
 * previous row's text. */
#define MENU2_TEXT_IDS_PER_SLOT 6u
#define MENU2_TEXT_BASE 3670u
#define MENU2_LIST_TEXT_BASE (MENU2_TEXT_BASE + Z63_MENU2_ROWS * MENU2_TEXT_IDS_PER_SLOT)
#define MENU2_LIST_PREV_TEXT (MENU2_LIST_TEXT_BASE + FX_Z63_MENU2_LIST_MAX)
#define MENU2_LIST_NEXT_TEXT (MENU2_LIST_PREV_TEXT + 1u)
#define MENU2_LIST_TEXT_END (MENU2_LIST_NEXT_TEXT + 1u)
/* Marks an ext row as a v2 self-declared row inside desc.control_id. */
#define MENU2_MARKER 0x4d32u

/* On-demand backing store for FX_Z63_MENU2_CONTROL_LIST rows. Zero heap
 * memory is held when no plugin uploads a list. */
#define MENU2_LIST_POOL 4u
#define MENU2_LIST_PAGE_CAP 32u
typedef struct {
    uint32_t in_use;
    uint32_t slot_index;
    uint32_t total;
    uint32_t selected;
    uint16_t (*labels)[FX_Z63_MENU2_LIST_LABEL_UTF16];
} FxZ63Menu2ListBuf;
static FxZ63Menu2ListBuf s_list_pool[MENU2_LIST_POOL];
static _Atomic uint32_t s_list_lock;
static uint16_t s_list_page_labels[MENU2_LIST_PAGE_CAP][FX_Z63_MENU2_LIST_LABEL_UTF16];
static uint32_t s_list_page_offset;
static uint32_t s_list_page_count;
static uint16_t s_list_prev_buf[16];
static uint16_t s_list_next_buf[16];

static void list_lock(void) {
    uint32_t expected = 0u, spins = 0u;
    while (!atomic_compare_exchange_weak_explicit(
        &s_list_lock, &expected, 1u, memory_order_acquire, memory_order_relaxed)) {
        expected = 0u;
        /* The holder may be a task of lower priority: let it run. */
        if (++spins % 256u == 0u) (void)fx_card_boot_wait_ms(0, 1u);
    }
}
static void list_unlock(void) {
    atomic_store_explicit(&s_list_lock, 0u, memory_order_release);
}
static FxZ63Menu2ListBuf *list_find_locked(uint32_t slot_index) {
    for (uint32_t i = 0u; i < MENU2_LIST_POOL; ++i)
        if (s_list_pool[i].in_use && s_list_pool[i].slot_index == slot_index)
            return &s_list_pool[i];
    return 0;
}
static void list_release_locked(FxZ63Menu2ListBuf *buf) {
    if (!buf) return;
    if (buf->labels)
        fx_card_boot_release(0, buf->labels);
    memset(buf, 0, sizeof(*buf));
}
static void list_release_slot(uint32_t slot_index) {
    list_lock();
    list_release_locked(list_find_locked(slot_index));
    list_unlock();
}
static uint32_t list_append_u32(uint16_t *dst, uint32_t cap, uint32_t pos, uint32_t val) {
    char tmp[12];
    uint32_t n = 0u;
    if (!val) tmp[n++] = '0';
    else while (val && n < sizeof(tmp)) { tmp[n++] = (char)('0' + (val % 10u)); val /= 10u; }
    while (n && pos + 1u < cap) dst[pos++] = (uint16_t)(uint8_t)tmp[--n];
    dst[pos] = 0u;
    return pos;
}
static void list_format_pager(uint16_t *dst, uint32_t cap, uint16_t arrow,
                              uint32_t page, uint32_t pages) {
    uint32_t pos = 0u;
    if (pos + 2u < cap) { dst[pos++] = arrow; dst[pos++] = ' '; }
    pos = list_append_u32(dst, cap, pos, page + 1u);
    if (pos + 1u < cap) dst[pos++] = '/';
    (void)list_append_u32(dst, cap, pos, pages ? pages : 1u);
}

/* Live font for the glyph check; the stock font is outside this loader. */
static const struct z63_font_ops *font_ops(void)
{
    FxZ63PortState *port = fx_z63_port_state();
    z63_assets_backend_t *backend = port ? fx_z63_assets_backend(port) : 0;
    return backend ? &backend->font : 0;
}

int z63_menu2_is_declared(const FxZ63NativeExtRow *row)
{
    return row && row->in_use && row->desc.control_id == MENU2_MARKER;
}

FxZ63Menu2Slot *z63_menu2_slot(FxZ63PortState *port, uint32_t handle)
{
    if (!port || !handle || handle > Z63_MENU2_ROWS)
        return 0;
    FxZ63Menu2Slot *slot = &port->menu2.slots[handle - 1u];
    return slot->in_use ? slot : 0;
}

FxZ63Menu2Slot *z63_menu2_declared(FxZ63PortState *port, const FxZ63NativeExtRow *row)
{
    if (!port || !z63_menu2_is_declared(row))
        return 0;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (slot->in_use && slot->ext_slot < Z63_GATE_MAX_FEATURES &&
            &port->ext_rows[slot->ext_slot] == row)
            return slot;
    }
    return 0;
}

uint32_t z63_menu2_text_base(void) { return MENU2_TEXT_BASE; }
uint32_t z63_menu2_text_end(void) { return MENU2_LIST_TEXT_END; }
uint32_t z63_menu2_list_text_base(void) { return MENU2_LIST_TEXT_BASE; }
uint32_t z63_menu2_list_prev_text_id(void) { return MENU2_LIST_PREV_TEXT; }
uint32_t z63_menu2_list_next_text_id(void) { return MENU2_LIST_NEXT_TEXT; }

void z63_menu2_text_ids(const FxZ63Menu2Slot *slot, FxZ63Menu2Text *out)
{
    out->title = MENU2_TEXT_BASE + slot->text_slot * MENU2_TEXT_IDS_PER_SLOT;
    out->help = out->title + 1u;
    for (uint32_t i = 0u; i < FX_Z63_MENU2_OPTIONS; ++i)
        out->option[i] = out->title + 2u + i;
}

int z63_menu2_place_supported(uint32_t place)
{
    return place < FX_Z63_MENU_PLACE_COUNT && ((z63_menu2_place_mask() >> place) & 1u);
}

uint32_t z63_menu2_place_mask(void)
{
    return ((1u << FX_Z63_MENU_PLACE_COUNT) - (1u << FX_Z63_MENU_PLACE_CAT_PHOTO)) &
           ~(1u << FX_Z63_MENU_PLACE_RETIRED_12);
}

static uint32_t utf16_length(const uint16_t *text, uint32_t cap)
{
    uint32_t n = 0u;
    while (n < cap && text[n])
        ++n;
    return n;
}

/* UTF-16 must be NUL terminated, zero padded after the terminator, and
 * free of surrogates and control characters. Empty is allowed only for
 * optional text (help, unused options). */
static int utf16_valid(const uint16_t *text, uint32_t cap, int allow_empty)
{
    uint32_t n = utf16_length(text, cap);
    if (n >= cap)
        return 0;
    if (!n)
        return allow_empty;
    for (uint32_t i = n + 1u; i < cap; ++i)
        if (text[i])
            return 0;
    for (uint32_t i = 0u; i < n; ++i) {
        uint16_t unit = text[i];
        if (unit < 0x20u || (unit >= 0xd800u && unit <= 0xdfffu) || unit == 0xfffeu || unit == 0xffffu)
            return 0;
    }
    return 1;
}

/* Text longer than the native row can show is refused, not truncated. */
static const uint32_t MENU2_TITLE_MAX = 16u;
static const uint32_t MENU2_HELP_MAX = 30u;
static const uint32_t MENU2_OPTION_MAX = 12u;

/* The first character the user's own font cannot draw, or 0. */
static uint16_t glyph_missing(const uint16_t *text, uint32_t cap)
{
    const struct z63_font_ops *ops = font_ops();
    for (uint32_t i = 0u; i < cap && text[i]; ++i)
        if (text[i] >= 0x80u && !z63_font_glyph_present(ops, text[i]))
            return text[i];
    return 0u;
}

static int text_ok(const uint16_t *text, uint32_t cap, uint32_t max, int allow_empty)
{
    return utf16_valid(text, cap, allow_empty) && utf16_length(text, cap) <= max;
}

static int id_valid(const char *id)
{
    uint32_t n = 0u;
    while (n < FX_Z63_MENU2_ID_BYTES && id[n]) {
        char c = id[n];
        int ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                 c == '_' || c == '-' || c == '.';
        if (!ok)
            return 0;
        ++n;
    }
    return n > 0u && n < FX_Z63_MENU2_ID_BYTES;
}

static int id_equal(const char *a, const char *b)
{
    if (!a || !b)
        return 0;
    for (uint32_t i = 0u; i < FX_Z63_MENU2_ID_BYTES; ++i) {
        if (a[i] != b[i])
            return 0;
        if (!a[i])
            return 1;
    }
    return 1;
}

static int control_valid(uint32_t control)
{
    return control >= FX_Z63_MENU2_CONTROL_TOGGLE && control <= FX_Z63_MENU2_CONTROL_LIST;
}

const char *z63_menu2_validate_reason(const FxZ63Menu2Row *row)
{
    if (!row) return "null";
    if (row->size != (uint32_t)sizeof(*row)) return "size";
    if (row->version != FX_Z63_MENU2_VERSION) return "ver";
    if (row->reserved) return "resv";
    if (row->visible > 1u) return "vis";
    if (row->enabled > 1u) return "en";
    if (!id_valid(row->id)) return "id";
    if (!z63_menu2_place_supported(row->place)) return "place";
    if (!control_valid(row->control)) return "ctrl";
    if (!text_ok(row->title_zh, FX_Z63_MENU2_TEXT_UTF16, MENU2_TITLE_MAX, 0) ||
        !text_ok(row->title_en, FX_Z63_MENU2_TEXT_UTF16, MENU2_TITLE_MAX, 0))
        return "title";
    if (!text_ok(row->help_zh, FX_Z63_MENU2_HELP_UTF16, MENU2_HELP_MAX, 1) ||
        !text_ok(row->help_en, FX_Z63_MENU2_HELP_UTF16, MENU2_HELP_MAX, 1))
        return "help";
    if (row->control == FX_Z63_MENU2_CONTROL_CHOICE) {
        if (row->option_count == 0u || row->option_count > FX_Z63_MENU2_OPTIONS)
            return "opt_cnt";
        if (row->value >= row->option_count) return "val";
    } else if (row->control == FX_Z63_MENU2_CONTROL_RADIO) {
        if (row->option_count < 2u || row->option_count > 3u) return "opt_cnt";
        if (row->value >= row->option_count) return "val";
    } else if (row->control == FX_Z63_MENU2_CONTROL_STATUS) {
        if (row->option_count != 1u) return "opt_cnt";
        if (row->value) return "val";
    } else if (row->control == FX_Z63_MENU2_CONTROL_LIST) {
        if (row->option_count) return "opt_cnt";
        if (row->value != FX_Z63_MENU2_LIST_NO_SELECTION &&
            row->value >= FX_Z63_MENU2_LIST_MAX) return "val";
    } else if (row->option_count || row->value > 1u) {
        return row->option_count ? "opt_cnt" : "val";
    }
    for (uint32_t i = 0u; i < row->option_count; ++i)
        if (!text_ok(row->options[i], FX_Z63_MENU2_OPTION_UTF16, MENU2_OPTION_MAX, 0))
            return "opt_txt";
    return "ok";
}

FxResult z63_menu2_validate(const FxZ63Menu2Row *row)
{
    const char *reason = z63_menu2_validate_reason(row);
    return (reason[0] == 'o' && reason[1] == 'k' && reason[2] == '\0')
        ? FX_OK : FX_ARGUMENT;
}

static int id_taken(FxZ63PortState *port, const char *id)
{
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i)
        if (port->menu2.slots[i].in_use && port->menu2.slots[i].owner != 0u &&
            id_equal(port->menu2.slots[i].id, id))
            return 1;
    /* A plugin row may not shadow a Port catalog feature by name. */
    size_t count = 0u;
    const z63_extension_desc_t *catalog = z63_feature_catalog(&count);
    for (size_t i = 0u; catalog && i < count; ++i)
        if (id_equal(catalog[i].id, id))
            return 1;
    return 0;
}

static FxZ63Menu2Slot *evict_cached_id(FxZ63PortState *port, const char *id);
static void wipe_slot(FxZ63Menu2Slot *slot);
static void refresh_shown_text(FxZ63Menu2Slot *slot);

static uint32_t gate_code_alloc(FxZ63PortState *port)
{
    /* Codes above the catalog identify a v2 row to z63.gate; they never
     * enter the catalog's enabled_mask or GATE.CFG. */
    for (uint32_t code = Z63_MENU2_GATE_BASE; code <= Z63_MENU2_GATE_MAX; ++code) {
        uint64_t bit = UINT64_C(1) << (code - Z63_MENU2_GATE_BASE);
        if (!(port->menu2.gate_used & bit)) {
            port->menu2.gate_used |= bit;
            return code;
        }
    }
    return 0u;
}

static void copy_row(FxZ63Menu2Slot *slot, const FxZ63Menu2Row *row)
{
    slot->option_count = row->option_count;
    slot->value = row->value;
    for (uint32_t i = 0u; i < FX_Z63_MENU2_ID_BYTES; ++i)
        slot->id[i] = row->id[i];
    for (uint32_t i = 0u; i < FX_Z63_MENU2_TEXT_UTF16; ++i) {
        slot->title[0][i] = row->title_zh[i];
        slot->title[1][i] = row->title_en[i];
    }
    for (uint32_t i = 0u; i < FX_Z63_MENU2_HELP_UTF16; ++i) {
        slot->help[0][i] = row->help_zh[i];
        slot->help[1][i] = row->help_en[i];
    }
    for (uint32_t o = 0u; o < FX_Z63_MENU2_OPTIONS; ++o)
        for (uint32_t i = 0u; i < FX_Z63_MENU2_OPTION_UTF16; ++i)
            slot->options[o][i] = row->options[o][i];
}

/* The Port's Setup projection (sync_setup_rows) only lists ext rows that are
 * visible, so a v2 row occupies an ext_rows slot only when it targets Setup. */
static void project_ext(FxZ63PortState *port, FxZ63Menu2Slot *slot)
{
    if (slot->ext_slot >= Z63_GATE_MAX_FEATURES)
        return;
    FxZ63NativeExtRow *ext = &port->ext_rows[slot->ext_slot];
    memset(ext, 0, sizeof(*ext));
    ext->in_use = 1u;
    ext->visible = slot->visible && slot->place == FX_Z63_MENU_PLACE_NATIVE_SETUP;
    ext->dense_text_id = MENU2_TEXT_BASE + slot->text_slot * MENU2_TEXT_IDS_PER_SLOT;
    ext->desc.id = slot->id;
    ext->desc.id_code = slot->gate_code;
    ext->desc.control_id = MENU2_MARKER;
    ext->desc.native_area = Z63_MENU_AREA_SETUP;
    ext->desc.native_page = SETUP_PAGE;
    ext->desc.native_order = (int32_t)slot->order;
    ext->desc.row_id = 0x7fc0u + slot->text_slot;
}

/* Registry diagnostics for DIAG.TXT (monotonic counters, no card I/O). */
#define MENU2_REJ_CAP 16u
static _Atomic uint32_t s_m2_reg_ok, s_m2_reg_fail, s_m2_reg_last_rc, s_m2_reg_last_fail_rc;
static FxZ63Menu2Rej s_m2_rej[MENU2_REJ_CAP];
static _Atomic uint32_t s_m2_rej_count;

static void record_rej(const FxZ63Menu2Row *row, FxResult rc, const char *reason)
{
    uint32_t idx = atomic_fetch_add_explicit(&s_m2_rej_count, 1u, memory_order_relaxed) % MENU2_REJ_CAP;
    FxZ63Menu2Rej *e = &s_m2_rej[idx];
    uint32_t i = 0u;
    for (; i + 1u < FX_Z63_MENU2_ID_BYTES && row && row->id[i]; ++i) {
        char c = row->id[i];
        e->id[i] = (c >= 0x21 && c <= 0x7e && c != ',' && c != ':') ? c : '?';
    }
    e->id[i] = '\0';
    for (i = 0u; i + 1u < sizeof(e->reason) && reason && reason[i]; ++i)
        e->reason[i] = reason[i];
    e->reason[i] = '\0';
    e->place = row ? row->place : 0u;
    e->rc = (int32_t)rc;
}

uint32_t z63_menu2_rej_copy(FxZ63Menu2Rej *out, uint32_t cap)
{
    if (!out || !cap) return 0u;
    uint32_t total = atomic_load_explicit(&s_m2_rej_count, memory_order_acquire);
    uint32_t n = total < MENU2_REJ_CAP ? total : MENU2_REJ_CAP;
    if (n > cap) n = cap;
    uint32_t start = total >= n ? (total - n) % MENU2_REJ_CAP : 0u;
    for (uint32_t i = 0u; i < n; ++i)
        out[i] = s_m2_rej[(start + i) % MENU2_REJ_CAP];
    return n;
}

/* A gap in the user's font must not take a row away: the row stays, and DIAG.TXT names the character. */
static void note_glyphs(const FxZ63Menu2Row *row)
{
    static const char hex[] = "0123456789ABCDEF";
    uint16_t cp = glyph_missing(row->title_zh, FX_Z63_MENU2_TEXT_UTF16);
    if (!cp) cp = glyph_missing(row->help_zh, FX_Z63_MENU2_HELP_UTF16);
    for (uint32_t i = 0u; i < row->option_count && !cp; ++i)
        cp = glyph_missing(row->options[i], FX_Z63_MENU2_OPTION_UTF16);
    if (!cp) return;
    char reason[] = "glyph_0000";
    for (uint32_t i = 0u; i < 4u; ++i) reason[6u + i] = hex[cp >> (12u - 4u * i) & 15u];
    record_rej(row, FX_OK, reason);
}

static FxResult record_reg_rc(FxResult rc)
{
    atomic_store_explicit(&s_m2_reg_last_rc, (uint32_t)rc, memory_order_release);
    if (rc == FX_OK) {
        atomic_fetch_add_explicit(&s_m2_reg_ok, 1u, memory_order_relaxed);
    } else {
        atomic_fetch_add_explicit(&s_m2_reg_fail, 1u, memory_order_relaxed);
        atomic_store_explicit(&s_m2_reg_last_fail_rc, (uint32_t)rc, memory_order_release);
    }
    return rc;
}

void z63_menu2_reg_stats(uint32_t *ok, uint32_t *fail, uint32_t *last_rc,
                         uint32_t *last_fail_rc, uint32_t *in_use)
{
    if (ok) *ok = atomic_load_explicit(&s_m2_reg_ok, memory_order_acquire);
    if (fail) *fail = atomic_load_explicit(&s_m2_reg_fail, memory_order_acquire);
    if (last_rc) *last_rc = atomic_load_explicit(&s_m2_reg_last_rc, memory_order_acquire);
    if (last_fail_rc) *last_fail_rc = atomic_load_explicit(&s_m2_reg_last_fail_rc, memory_order_acquire);
    if (in_use) {
        uint32_t n = 0u;
        FxZ63PortState *port = fx_z63_port_state();
        if (port)
            for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i)
                if (port->menu2.slots[i].in_use) ++n;
        *in_use = n;
    }
}

FxResult z63_menu2_register(FxZ63PortState *port, const FxZ63Menu2Row *row,
                            FxPlatformOwner *owner, uint64_t token, uint32_t *handle)
{
    if (!port || !handle) {
        record_rej(row, FX_ARGUMENT, "null");
        return record_reg_rc(FX_ARGUMENT);
    }
    *handle = 0u;
    const char *reason = z63_menu2_validate_reason(row);
    if (!(reason[0] == 'o' && reason[1] == 'k' && reason[2] == '\0')) {
        record_rej(row, FX_ARGUMENT, reason);
        return record_reg_rc(FX_ARGUMENT);
    }
    if (id_taken(port, row->id)) {
        record_rej(row, FX_STATE, "dup");
        return record_reg_rc(FX_STATE);
    }
    /* A live plugin takes over any cached offline toggle row sharing this id,
     * in the same slot: the page that shows it can be open at this moment. */
    FxZ63Menu2Slot *slot = evict_cached_id(port, row->id);
    const int takeover = slot != 0;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS && !slot; ++i)
        if (!port->menu2.slots[i].in_use)
            slot = &port->menu2.slots[i];
    if (!slot) {
        record_rej(row, FX_BUDGET, "budget");
        return record_reg_rc(FX_BUDGET);
    }
    uint32_t ext = UINT32_MAX;
    if (row->place == FX_Z63_MENU_PLACE_NATIVE_SETUP) {
        for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i)
            if (!port->ext_rows[i].in_use) {
                ext = i;
                break;
            }
        if (ext == UINT32_MAX) {
            record_rej(row, FX_BUDGET, "ext_full");
            return record_reg_rc(FX_BUDGET);
        }
    }
    uint32_t gate = gate_code_alloc(port);
    if (!gate) {
        record_rej(row, FX_BUDGET, "gate_full");
        return record_reg_rc(FX_BUDGET);
    }
    wipe_slot(slot);
    slot->place = row->place;
    slot->control = row->control;
    slot->order = (uint32_t)row->order;
    slot->visible = row->visible;
    slot->enabled = row->enabled;
    copy_row(slot, row);
    slot->in_use = 1u;
    slot->gate_code = gate;
    slot->ext_slot = ext;
    slot->text_slot = (uint32_t)(slot - port->menu2.slots);
    slot->owner = owner ? owner->owner : 0u;
    slot->token = token;
    project_ext(port, slot);
    if (takeover) refresh_shown_text(slot);
    z63_menu2_sync(port);
    *handle = slot->text_slot + 1u;
    note_glyphs(row);
    return record_reg_rc(FX_OK);
}

FxResult z63_menu2_update(FxZ63PortState *port, uint32_t handle,
                          const FxZ63Menu2Update *change)
{
    if (!change)
        return FX_ARGUMENT;
    FxZ63Menu2Slot *slot = z63_menu2_slot(port, handle);
    if (!slot)
        return FX_STALE;
    if (change->reserved || change->visible > 1u || change->enabled > 1u)
        return FX_ARGUMENT;
    if (slot->control == FX_Z63_MENU2_CONTROL_CHOICE ||
        slot->control == FX_Z63_MENU2_CONTROL_RADIO) {
        if (change->value >= slot->option_count)
            return FX_ARGUMENT;
    } else if (slot->control == FX_Z63_MENU2_CONTROL_STATUS) {
        if (change->value)
            return FX_ARGUMENT;
    } else if (slot->control == FX_Z63_MENU2_CONTROL_LIST) {
        if (change->value != FX_Z63_MENU2_LIST_NO_SELECTION &&
            change->value >= FX_Z63_MENU2_LIST_MAX)
            return FX_ARGUMENT;
    } else if (change->value > 1u) {
        return FX_ARGUMENT;
    }
    for (uint32_t i = 0u; i < slot->option_count; ++i)
        if (!text_ok(change->options[i], FX_Z63_MENU2_OPTION_UTF16, MENU2_OPTION_MAX, 0))
            return FX_ARGUMENT;
    /* Radio exclusivity & stale-update guard: if the user already queued a
     * newer radio click for this plugin's own page, do not let an in-flight
     * UPDATE from an earlier click pull selection/cursor back. Once the newer
     * event is consumed (including failure rollback), UPDATE applies normally. */
    int radio_pending = 0;
    if (slot->control == FX_Z63_MENU2_CONTROL_RADIO &&
        slot->place == FX_Z63_MENU_PLACE_OWN_PAGE) {
        for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
            FxZ63Menu2Slot *other = &port->menu2.slots[i];
            if (other->in_use && other->owner == slot->owner &&
                other->place == FX_Z63_MENU_PLACE_OWN_PAGE &&
                other->control == FX_Z63_MENU2_CONTROL_RADIO &&
                other->event_count > 0u) {
                radio_pending = 1;
                break;
            }
        }
    }
    int radio_changed = 0;
    if (!radio_pending) {
        if (slot->control == FX_Z63_MENU2_CONTROL_RADIO &&
            slot->place == FX_Z63_MENU_PLACE_OWN_PAGE &&
            change->value == 1u) {
            if (slot->value != 1u)
                radio_changed = 1;
            for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
                FxZ63Menu2Slot *other = &port->menu2.slots[i];
                if (other != slot && other->in_use &&
                    other->owner == slot->owner &&
                    other->place == FX_Z63_MENU_PLACE_OWN_PAGE &&
                    other->control == FX_Z63_MENU2_CONTROL_RADIO &&
                    other->value == 1u) {
                    other->value = 0u;
                    radio_changed = 1;
                }
            }
        } else if (slot->control == FX_Z63_MENU2_CONTROL_RADIO &&
                   slot->value != change->value) {
            radio_changed = 1;
        }
        slot->value = change->value;
    }
    slot->visible = change->visible;
    slot->enabled = change->enabled;
    for (uint32_t i = 0u; i < slot->option_count; ++i)
        for (uint32_t k = 0u; k < FX_Z63_MENU2_OPTION_UTF16; ++k)
            slot->options[i][k] = change->options[i][k];
    refresh_shown_text(slot);
    project_ext(port, slot);
    z63_menu2_sync(port);
    {
        uint32_t idx = (uint32_t)(slot - port->menu2.slots);
        if (idx < Z63_MENU2_ROWS)
            atomic_fetch_add_explicit(&s_update_seq[idx], 1u, memory_order_release);
    }
    if (radio_changed) {
        FX_WEAK_DECL(void, fx_z63_menu_radio_sync, (FxZ63PortState *, uint32_t));
        if (FX_WEAK_HOOK_PRESENT(fx_z63_menu_radio_sync))
            fx_z63_menu_radio_sync(port, slot->owner);
    }
    return FX_OK;
}

/* Everything but the text: an open page may still draw it. */
static void wipe_slot(FxZ63Menu2Slot *slot)
{
    memset(slot, 0, offsetof(FxZ63Menu2Slot, text_buf));
    uint8_t *rest = (uint8_t *)slot->text_buf + sizeof(slot->text_buf);
    memset(rest, 0, (size_t)((uint8_t *)(slot + 1) - rest));
}

static void clear_slot(FxZ63PortState *port, FxZ63Menu2Slot *slot)
{
    uint32_t idx = (uint32_t)(slot - port->menu2.slots);
    list_release_slot(slot->text_slot);
    if (slot->ext_slot < Z63_GATE_MAX_FEATURES)
        memset(&port->ext_rows[slot->ext_slot], 0, sizeof(port->ext_rows[slot->ext_slot]));
    if (slot->gate_code >= Z63_MENU2_GATE_BASE && slot->gate_code <= Z63_MENU2_GATE_MAX) {
        uint64_t bit = UINT64_C(1) << (slot->gate_code - Z63_MENU2_GATE_BASE);
        port->menu2.gate_used &= ~bit;
    }
    if (idx < Z63_MENU2_ROWS)
        memset(s_cached_mod_id[idx], 0, sizeof(s_cached_mod_id[idx]));
    if (idx < Z63_MENU2_ROWS) {
        atomic_store_explicit(&s_cached_load[idx], CACHED_LOAD_NONE, memory_order_release);
        atomic_store_explicit(&s_update_seq[idx], 0u, memory_order_release);
    }
    wipe_slot(slot);
}

int z63_menu2_is_cached(const FxZ63Menu2Slot *slot)
{
    return slot && slot->in_use && slot->owner == 0u &&
           slot->gate_code >= 1u && slot->gate_code < Z63_MENU2_GATE_BASE;
}

static FxZ63Menu2Slot *evict_cached_id(FxZ63PortState *port, const char *id)
{
    FxZ63Menu2Slot *freed = 0;
    if (!port || !id) return 0;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (z63_menu2_is_cached(slot) && id_equal(slot->id, id)) {
            clear_slot(port, slot);
            freed = slot;
        }
    }
    return freed;
}

int z63_menu2_next_load(FxZ63PortState *port, char id[FX_BPKG_MENU_MOD_BYTES])
{
    if (!port || !id) return 0;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        if (atomic_load_explicit(&s_cached_load[i], memory_order_acquire) != CACHED_LOAD_WANTED ||
            !z63_menu2_is_cached(&port->menu2.slots[i]) || !s_cached_mod_id[i][0])
            continue;
        memcpy(id, s_cached_mod_id[i], FX_BPKG_MENU_MOD_BYTES);
        id[FX_BPKG_MENU_MOD_BYTES - 1u] = '\0';
        return 1;
    }
    return 0;
}

void z63_menu2_load_result(FxZ63PortState *port, const char *id, int loaded)
{
    if (!port || !id) return;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (!z63_menu2_is_cached(slot) || !id_equal(s_cached_mod_id[i], id)) continue;
        /* A plugin that began and then failed took its row away; this is a new
         * one from the cache that knows only the switch. */
        atomic_store_explicit(&s_cached_load[i], !loaded && slot->value ? CACHED_LOAD_FAILED : CACHED_LOAD_NONE,
                              memory_order_release);
        refresh_shown_text(slot);
    }
}

FxResult z63_menu2_unregister(FxZ63PortState *port, uint32_t handle)
{
    FxZ63Menu2Slot *slot = z63_menu2_slot(port, handle);
    if (!slot)
        return FX_STALE;
    clear_slot(port, slot);
    z63_menu2_sync(port);
    return FX_OK;
}

void z63_menu2_release_owner(FxZ63PortState *port, const FxPlatformOwner *owner)
{
    if (!port || !owner)
        return;
    int changed = 0;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (slot->in_use && slot->owner == owner->owner) {
            clear_slot(port, slot);
            changed = 1;
        }
    }
    if (port->menu2.own_page_owner == owner->owner)
        port->menu2.own_page_owner = 0u;
    if (changed || port->menu2.own_page_owner == 0u)
        z63_menu2_sync(port);
}

FxResult z63_menu2_next_event(FxZ63PortState *port, uint32_t handle,
                              FxZ63Menu2Event *out)
{
    FxZ63Menu2Slot *slot = z63_menu2_slot(port, handle);
    if (!out)
        return FX_ARGUMENT;
    if (!slot)
        return FX_STALE;
    if (!slot->event_count)
        return FX_EMPTY;
    out->event = slot->events[slot->event_head].event;
    out->value = slot->events[slot->event_head].value;
    out->handle = handle;
    out->reserved = 0u;
    slot->event_head = (slot->event_head + 1u) % Z63_MENU2_EVENTS;
    --slot->event_count;
    return FX_OK;
}

static int slot_visible(const FxZ63PortState *port, const FxZ63Menu2Slot *slot)
{
    if (!slot->in_use || !slot->visible)
        return 0;
    /* Master switch off: no plugin row is shown anywhere. */
    return atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire) != 0u;
}

/* Insert by order into out[cap], keeping the first `cap` rows. Callers may pass
 * a single entry just to ask "is there any row", so never look past it. */
static uint32_t insert_by_order(FxZ63Menu2Slot **out, uint32_t count, uint32_t cap,
                                FxZ63Menu2Slot *slot)
{
    uint32_t at = count;
    while (at > 0u && out[at - 1u]->order > slot->order)
        --at;
    if (at >= cap)
        return count;
    uint32_t last = count < cap ? count : cap - 1u;
    for (uint32_t k = last; k > at; --k)
        out[k] = out[k - 1u];
    out[at] = slot;
    return count < cap ? count + 1u : count;
}

static uint32_t collect(FxZ63PortState *port, uint32_t place_min, uint32_t place_max,
                        FxZ63Menu2Slot **out, uint32_t cap)
{
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (!slot_visible(port, slot) || slot->place < place_min || slot->place > place_max)
            continue;
        count = insert_by_order(out, count, cap, slot);
    }
    return count;
}

uint32_t z63_menu2_category(FxZ63PortState *port, uint32_t category,
                            FxZ63Menu2Slot **out, uint32_t cap)
{
    if (!port || category == 0u || category > 4u)
        return 0u;
    return collect(port, category, category, out, cap);
}

uint32_t z63_menu2_native(FxZ63PortState *port, FxZ63Menu2Slot **out, uint32_t cap)
{
    if (!port)
        return 0u;
    return collect(port, FX_Z63_MENU_PLACE_NATIVE_SETUP, FX_Z63_MENU_PLACE_NATIVE_SETUP, out, cap);
}

FxZ63Menu2Slot *z63_menu2_place_slot(FxZ63PortState *port, uint32_t place)
{
    if (!port || !z63_menu2_place_supported(place))
        return 0;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (slot_visible(port, slot) && slot->place == place)
            return slot;
    }
    return 0;
}

uint32_t z63_menu2_place_owner(FxZ63PortState *port, uint32_t place)
{
    FxZ63Menu2Slot *slot = z63_menu2_place_slot(port, place);
    return slot ? slot->owner : 0u;
}

uint32_t z63_menu2_place_rows(FxZ63PortState *port, uint32_t place,
                              FxZ63Menu2Slot **out, uint32_t cap)
{
    if (!port || !out || !cap || !z63_menu2_place_supported(place))
        return 0u;
    return collect(port, place, place, out, cap);
}

uint32_t z63_menu2_own_page(FxZ63PortState *port, uint32_t owner, FxZ63Menu2Slot **out, uint32_t cap)
{
    uint32_t count = 0u;
    if (!port || !out)
        return 0u;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (!slot_visible(port, slot) || slot->owner != owner ||
            slot->place != FX_Z63_MENU_PLACE_OWN_PAGE)
            continue;
        count = insert_by_order(out, count, cap, slot);
    }
    return count;
}

/* Compose "<title>" or "<title>: <value>" into a Port-owned per-slot buffer. */
static const uint16_t *row_text(FxZ63Menu2Slot *slot, int32_t language, uint32_t *bytes)
{
    uint32_t li = language == 9 ? 1u : 0u;
    static const uint16_t on_zh[] = {':', ' ', 0x5f00u, 0x542fu, 0u};
    static const uint16_t off_zh[] = {':', ' ', 0x5173u, 0x95edu, 0u};
    static const uint16_t on_tw[] = {':', ' ', 0x958bu, 0x555fu, 0u};
    static const uint16_t off_tw[] = {':', ' ', 0x95dcu, 0x9589u, 0u};
    static const uint16_t on_en[] = {':', ' ', 'O', 'N', 0u};
    static const uint16_t off_en[] = {':', ' ', 'O', 'F', 'F', 0u};
    static const uint16_t *const on[3] = {on_zh, on_tw, on_en};
    static const uint16_t *const off[3] = {off_zh, off_tw, off_en};
    /* Same convention as the Port text: 9 = Traditional, anything else = Simplified. */
    uint32_t lang = li;
    static const uint16_t sep[] = {':', ' ', 0u};
    uint16_t *buffer = slot->text_buf;
    const uint32_t cap = Z63_MENU2_TEXT_BUF;
    uint32_t pos = 0u;
    for (uint32_t i = 0u; slot->title[li][i] && pos + 1u < cap; ++i)
        buffer[pos++] = slot->title[li][i];
    const uint16_t *suffix = 0;
    if (slot->control == FX_Z63_MENU2_CONTROL_TOGGLE)
        suffix = slot->value ? on[lang] : off[lang];
    else if (slot->control == FX_Z63_MENU2_CONTROL_CHOICE ||
             slot->control == FX_Z63_MENU2_CONTROL_STATUS)
        suffix = sep;
    if (suffix)
        while (*suffix && pos + 1u < cap)
            buffer[pos++] = *suffix++;
    const uint32_t row = (uint32_t)(slot - fx_z63_port_state()->menu2.slots);
    const uint32_t load = slot->value && row < Z63_MENU2_ROWS && z63_menu2_is_cached(slot)
        ? atomic_load_explicit(&s_cached_load[row], memory_order_acquire) : CACHED_LOAD_NONE;
    if (load != CACHED_LOAD_NONE) {
        static const uint16_t wait_zh[] = {' ', '(', 0x8f7du, 0x5165u, 0x4e2du, ')', ' ', 0u};
        static const uint16_t next_zh[] = {' ', '(', 0x91cdu, 0x542fu, 0x751fu, 0x6548u, ')', 0u};
        static const uint16_t wait_tw[] = {' ', '(', 0x8f09u, 0x5165u, 0x4e2du, ')', ' ', 0u};
        static const uint16_t next_tw[] = {' ', '(', 0x91cdu, 0x555fu, 0x751fu, 0x6548u, ')', 0u};
        static const uint16_t *const note[2][2] = {{wait_zh, next_zh}, {wait_tw, next_tw}};
        const uint16_t *text = note[li][load == CACHED_LOAD_FAILED];
        while (*text && pos + 1u < cap)
            buffer[pos++] = *text++;
    }
    if ((slot->control == FX_Z63_MENU2_CONTROL_CHOICE ||
         slot->control == FX_Z63_MENU2_CONTROL_STATUS) && slot->value < slot->option_count) {
        const uint16_t *option = slot->options[slot->value];
        while (*option && pos + 1u < cap)
            buffer[pos++] = *option++;
    } else if (slot->control == FX_Z63_MENU2_CONTROL_LIST) {
        list_lock();
        FxZ63Menu2ListBuf *buf = list_find_locked(slot->text_slot);
        if (buf && buf->labels && buf->selected < buf->total) {
            const uint16_t *s = sep;
            while (*s && pos + 1u < cap)
                buffer[pos++] = *s++;
            const uint16_t *lbl = buf->labels[buf->selected];
            for (uint32_t k = 0u; k < FX_Z63_MENU2_LIST_LABEL_UTF16 && lbl[k] && pos + 1u < cap; ++k)
                buffer[pos++] = lbl[k];
        }
        list_unlock();
    } else if (slot->control == FX_Z63_MENU2_CONTROL_SUBPAGE) {
        /* Show the currently selected sibling radio row's label on the parent
         * row (stock option-summary style, no extra status words). */
        FxZ63PortState *port = fx_z63_port_state();
        if (port) {
            for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
                const FxZ63Menu2Slot *child = &port->menu2.slots[i];
                if (child->in_use && child->visible &&
                    child->owner == slot->owner &&
                    child->place == FX_Z63_MENU_PLACE_OWN_PAGE &&
                    child->control == FX_Z63_MENU2_CONTROL_RADIO &&
                    child->value == 1u) {
                    const uint16_t *s = sep;
                    while (*s && pos + 1u < cap)
                        buffer[pos++] = *s++;
                    for (uint32_t k = 0u; child->title[li][k] && pos + 1u < cap; ++k)
                        buffer[pos++] = child->title[li][k];
                    break;
                }
            }
        }
    }
    buffer[pos] = 0u;
    *bytes = pos * 2u;
    if (row < Z63_MENU2_ROWS) {
        s_shown[row].length = (uint8_t)pos;
        s_shown[row].language = (uint8_t)li;
    }
    return buffer;
}

/* A row that changed without a key press: an open page draws the new text the
 * next time it draws the row, so it must fill the length the page knows. */
static void refresh_shown_text(FxZ63Menu2Slot *slot)
{
    const uint32_t row = (uint32_t)(slot - fx_z63_port_state()->menu2.slots);
    if (row >= Z63_MENU2_ROWS || !s_shown[row].length) return;
    const uint8_t length = s_shown[row].length;
    uint32_t bytes = 0u;
    (void)row_text(slot, s_shown[row].language ? 9 : 0, &bytes);
    uint32_t pos = bytes / 2u;
    if (pos >= length) return;
    while (pos < length) slot->text_buf[pos++] = ' ';
    slot->text_buf[pos] = 0u;
    s_shown[row].length = length;
}

int z63_menu2_text(int32_t language, int32_t id, const uint16_t **text, uint32_t *bytes)
{
    static const uint16_t empty[1] = {0u};
    FxZ63PortState *port = fx_z63_port_state();
    if (!text || !bytes || id < (int32_t)MENU2_TEXT_BASE || id >= (int32_t)z63_menu2_text_end())
        return 0;
    *text = empty;
    *bytes = 0u;
    if (id >= (int32_t)MENU2_LIST_TEXT_BASE && id < (int32_t)MENU2_LIST_TEXT_END) {
        *text = empty;
        *bytes = 0u;
        const uint16_t *chosen = 0;
        if (id == (int32_t)MENU2_LIST_PREV_TEXT) {
            chosen = s_list_prev_buf;
        } else if (id == (int32_t)MENU2_LIST_NEXT_TEXT) {
            chosen = s_list_next_buf;
        } else {
            uint32_t idx = (uint32_t)id - MENU2_LIST_TEXT_BASE;
            if (idx >= s_list_page_offset && idx < s_list_page_offset + s_list_page_count)
                chosen = s_list_page_labels[idx - s_list_page_offset];
        }
        if (chosen) {
            uint32_t len = 0u;
            while (chosen[len]) ++len;
            *text = chosen;
            *bytes = len * 2u;
        }
        return 1;
    }
    uint32_t offset = (uint32_t)id - MENU2_TEXT_BASE;
    uint32_t slot_index = offset / MENU2_TEXT_IDS_PER_SLOT;
    uint32_t index = offset % MENU2_TEXT_IDS_PER_SLOT;
    if (!port || slot_index >= Z63_MENU2_ROWS)
        return 1;
    /* text_buf is a Port-owned scratch buffer; writing it refreshes the value. */
    FxZ63Menu2Slot *slot = &port->menu2.slots[slot_index];
    if (!slot->in_use)
        return 1;
    uint32_t li = language == 9 ? 1u : 0u;
    const uint16_t *chosen = 0;
    if (index == 0u) {
        *text = row_text(slot, language, bytes);
        return 1;
    }
    if (index == 1u)
        chosen = slot->help[li];
    else if (index - 2u < slot->option_count)
        chosen = slot->options[index - 2u];
    if (!chosen)
        return 1;
    uint32_t length = 0u;
    while (chosen[length])
        ++length;
    *text = chosen;
    *bytes = length * 2u;
    return 1;
}

/* Offline cached toggle rows (unloaded plugin) switch z63.gate directly and
 * schedule deferred persistence: no plugin is there to take an event. */
static uint32_t cached_toggle_set(FxZ63PortState *port, FxZ63Menu2Slot *slot, uint32_t value)
{
    if (value > 1u || fx_z63_item51_record_busy() || !FX_WEAK_HOOK_PRESENT(fx_z63_fenestra_gate_set_feature))
        return 0u;
    if (fx_z63_fenestra_gate_set_feature(port, slot->gate_code, (int)value) < 0)
        return 0u;
    slot->value = value;
    const uint32_t row = (uint32_t)(slot - port->menu2.slots);
    if (row < Z63_MENU2_ROWS)
        atomic_store_explicit(&s_cached_load[row], value ? CACHED_LOAD_WANTED : CACHED_LOAD_NONE,
                              memory_order_release);
    if (FX_WEAK_HOOK_PRESENT(fx_z63_fenestra_gate_mark_dirty))
        fx_z63_fenestra_gate_mark_dirty(port);
    return 1u;
}

uint32_t z63_menu2_update_seq(const FxZ63Menu2Slot *slot)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !slot)
        return 0u;
    uint32_t idx = (uint32_t)(slot - port->menu2.slots);
    if (idx >= Z63_MENU2_ROWS)
        return 0u;
    return atomic_load_explicit(&s_update_seq[idx], memory_order_acquire);
}

int z63_menu2_is_dynamic_choice(const FxZ63Menu2Slot *slot)
{
    if (!slot || !slot->in_use ||
        slot->control != FX_Z63_MENU2_CONTROL_CHOICE ||
        slot->option_count != 2u)
        return 0;
    for (uint32_t k = 0u; k < FX_Z63_MENU2_OPTION_UTF16; ++k)
        if (slot->options[0][k] != slot->options[1][k])
            return 0;
    return 1;
}

uint32_t z63_menu2_select(void *context)
{
    FxZ63Menu2Slot *slot = (FxZ63Menu2Slot *)context;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !slot || !slot->in_use || !slot->visible || !slot->enabled)
        return 0u;
    if (!atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire))
        return 0u;
    /* Recording locks every row that could change capture state. */
    if (slot->control != FX_Z63_MENU2_CONTROL_STATUS && fx_z63_item51_record_busy())
        return 0u;
    uint32_t value = slot->value;
    if (slot->control == FX_Z63_MENU2_CONTROL_TOGGLE)
        value = slot->value ? 0u : 1u;
    else if (slot->control == FX_Z63_MENU2_CONTROL_CHOICE)
        value = (slot->value + 1u) % slot->option_count;
    else if (slot->control == FX_Z63_MENU2_CONTROL_RADIO)
        value = 1u;
    if (z63_menu2_is_cached(slot) && slot->control == FX_Z63_MENU2_CONTROL_TOGGLE)
        return cached_toggle_set(port, slot, value);
    if (slot->event_count >= Z63_MENU2_EVENTS)
        return 0u;
    uint32_t at = (slot->event_head + slot->event_count) % Z63_MENU2_EVENTS;
    slot->events[at].event = slot->control;
    slot->events[at].value = value;
    ++slot->event_count;
    /* Show the chosen value immediately for toggle/choice; for radio rows,
     * exclusively move selection to the pressed row so the cursor stays put.
     * If the plugin apply fails, its UPDATE reverts selection to the real tier. */
    if (slot->control == FX_Z63_MENU2_CONTROL_TOGGLE ||
        slot->control == FX_Z63_MENU2_CONTROL_CHOICE) {
        slot->value = value;
        /* The image area page picks one frame: turning a row on turns the
         * plugin's other rows there off before the page is drawn again. */
        if (slot->control == FX_Z63_MENU2_CONTROL_TOGGLE && value &&
            slot->place == FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA) {
            for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
                FxZ63Menu2Slot *other = &port->menu2.slots[i];
                if (other != slot && other->in_use &&
                    other->owner == slot->owner && other->place == slot->place &&
                    other->control == FX_Z63_MENU2_CONTROL_TOGGLE)
                    other->value = 0u;
            }
        }
    } else if (slot->control == FX_Z63_MENU2_CONTROL_RADIO &&
               slot->place == FX_Z63_MENU_PLACE_OWN_PAGE) {
        for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
            FxZ63Menu2Slot *other = &port->menu2.slots[i];
            if (other != slot && other->in_use &&
                other->owner == slot->owner &&
                other->place == FX_Z63_MENU_PLACE_OWN_PAGE &&
                other->control == FX_Z63_MENU2_CONTROL_RADIO &&
                other->value == 1u) {
                other->value = 0u;
            }
        }
        slot->value = 1u;
    }
    return 1u;
}

uint32_t z63_menu2_select_value(void *context, uint32_t value)
{
    FxZ63Menu2Slot *slot = (FxZ63Menu2Slot *)context;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !slot || !slot->in_use || !slot->visible || !slot->enabled)
        return 0u;
    if (!atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire))
        return 0u;
    if (z63_menu2_is_cached(slot) && slot->control == FX_Z63_MENU2_CONTROL_TOGGLE)
        return cached_toggle_set(port, slot, value);
    uint32_t ev = FX_Z63_MENU2_CONTROL_CHOICE;
    if (slot->control == FX_Z63_MENU2_CONTROL_TOGGLE) {
        if (value > 1u || slot->event_count >= Z63_MENU2_EVENTS)
            return 0u;
        ev = FX_Z63_MENU2_CONTROL_TOGGLE;
    } else if (slot->control == FX_Z63_MENU2_CONTROL_CHOICE ||
               slot->control == FX_Z63_MENU2_CONTROL_RADIO) {
        if (value >= slot->option_count)
            return 0u;
        /* Coalesce back-to-back CHOICE presses to the latest selection so a
         * slow plugin poll can never replay a stale intermediate choice or
         * drop the newest click when the ring is full. */
        if (slot->event_count > 0u) {
            uint32_t last = (slot->event_head + slot->event_count - 1u) % Z63_MENU2_EVENTS;
            if (slot->events[last].event == FX_Z63_MENU2_CONTROL_CHOICE) {
                slot->events[last].value = value;
                slot->value = value;
                return 1u;
            }
        }
        if (slot->event_count >= Z63_MENU2_EVENTS)
            return 0u;
    } else {
        return 0u;
    }
    uint32_t at = (slot->event_head + slot->event_count) % Z63_MENU2_EVENTS;
    slot->events[at].event = ev;
    slot->events[at].value = value;
    ++slot->event_count;
    /* Show the pressed option at once; the plugin's UPDATE puts the row
     * back on the real value if its apply is refused. */
    slot->value = value;
    return 1u;
}

#define MENU2_PLACE_HOOKS 4u
typedef struct {
    uint32_t place;
    uint32_t control;
    _Atomic(const FxZ63Menu2PlaceHook *) hook;
} FxZ63Menu2PlaceHookEntry;
static FxZ63Menu2PlaceHookEntry s_place_hooks[MENU2_PLACE_HOOKS];

void z63_menu2_bind_place_hook(uint32_t place, uint32_t control,
                               const FxZ63Menu2PlaceHook *hook)
{
    if (!z63_menu2_place_supported(place))
        return;
    for (uint32_t i = 0u; i < MENU2_PLACE_HOOKS; ++i) {
        if (s_place_hooks[i].place == place && s_place_hooks[i].control == control) {
            atomic_store_explicit(&s_place_hooks[i].hook, hook, memory_order_release);
            return;
        }
    }
    if (!hook)
        return;
    for (uint32_t i = 0u; i < MENU2_PLACE_HOOKS; ++i) {
        if (atomic_load_explicit(&s_place_hooks[i].hook, memory_order_acquire) == 0) {
            s_place_hooks[i].place = place;
            s_place_hooks[i].control = control;
            atomic_store_explicit(&s_place_hooks[i].hook, hook, memory_order_release);
            return;
        }
    }
}

static const FxZ63Menu2PlaceHook *find_place_hook(uint32_t place, uint32_t control)
{
    for (uint32_t i = 0u; i < MENU2_PLACE_HOOKS; ++i) {
        const FxZ63Menu2PlaceHook *h =
            atomic_load_explicit(&s_place_hooks[i].hook, memory_order_acquire);
        if (h && s_place_hooks[i].place == place && s_place_hooks[i].control == control)
            return h;
    }
    return 0;
}

int z63_menu2_place_available(const FxZ63PortState *port, uint32_t place,
                              uint32_t control)
{
    const FxZ63Menu2PlaceHook *h = find_place_hook(place, control);
    return (h && h->available) ? h->available(port) : 1;
}

FxResult z63_menu2_place_apply(FxZ63PortState *port, uint32_t place,
                               uint32_t control, uint32_t value)
{
    const FxZ63Menu2PlaceHook *h = find_place_hook(place, control);
    return (h && h->apply) ? h->apply(port, value) : FX_OK;
}

void z63_menu2_place_revert(FxZ63PortState *port, uint32_t place,
                            uint32_t control)
{
    const FxZ63Menu2PlaceHook *h = find_place_hook(place, control);
    if (h && h->revert)
        h->revert(port);
}

uint32_t z63_menu2_place_current(const FxZ63PortState *port, uint32_t place,
                                 uint32_t control, uint32_t fallback)
{
    const FxZ63Menu2PlaceHook *h = find_place_hook(place, control);
    return (h && h->current) ? h->current(port, fallback) : fallback;
}

void z63_menu2_sync(FxZ63PortState *port)
{
    if (!port)
        return;
    z63_menu2_refresh_cached(port);
    fx_z63_menu_sync_projection(port);
}

static int mod_id_present(const char *mod_id,
                          const char (*present_ids)[FX_BPKG_MENU_MOD_BYTES],
                          uint32_t present_count)
{
    if (!present_ids) return 1;
    for (uint32_t i = 0u; i < present_count; ++i) {
        int eq = 1;
        for (uint32_t k = 0u; k < FX_BPKG_MENU_MOD_BYTES; ++k) {
            if (present_ids[i][k] != mod_id[k]) { eq = 0; break; }
            if (!mod_id[k]) break;
        }
        if (eq) return 1;
    }
    return 0;
}

void z63_menu2_refresh_cached(FxZ63PortState *port)
{
    if (!port || !FX_WEAK_HOOK_PRESENT(fx_z63_fenestra_gate_feature_enabled))
        return;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (!z63_menu2_is_cached(slot)) continue;
        slot->value = fx_z63_fenestra_gate_feature_enabled(port, slot->gate_code) ? 1u : 0u;
    }
}

void z63_menu2_cache_clear(FxZ63PortState *port)
{
    if (!port) return;
    int changed = 0;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        if (z63_menu2_is_cached(&port->menu2.slots[i])) {
            clear_slot(port, &port->menu2.slots[i]);
            changed = 1;
        }
    }
    if (changed)
        fx_z63_menu_sync_projection(port);
}

void z63_menu2_prune_missing(FxZ63PortState *port,
                             const char (*present_ids)[FX_BPKG_MENU_MOD_BYTES],
                             uint32_t present_count)
{
    if (!port || !present_ids) return;
    int changed = 0;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (!z63_menu2_is_cached(slot)) continue;
        if (!mod_id_present(s_cached_mod_id[i], present_ids, present_count)) {
            clear_slot(port, slot);
            changed = 1;
        }
    }
    if (changed)
        fx_z63_menu_sync_projection(port);
}

FxResult z63_menu2_load_cache(FxZ63PortState *port, const uint8_t *raw, uint32_t bytes,
                              const char (*present_ids)[FX_BPKG_MENU_MOD_BYTES],
                              uint32_t present_count)
{
    if (!port || !raw) return FX_ARGUMENT;
    uint32_t count = 0u;
    FxResult pr = fx_boot_menu_cache_parse(raw, bytes, 0, 0u, &count);
    if (pr != FX_OK) return pr;
    if (count == 0u) return FX_OK;
    uint32_t buf_bytes = count * (uint32_t)sizeof(FxBootMenuCacheEntry);
    FxBootMenuCacheEntry *entries = (FxBootMenuCacheEntry *)fx_card_boot_allocate(0, buf_bytes);
    if (!entries) return FX_BUDGET;
    pr = fx_boot_menu_cache_parse(raw, bytes, entries, count, &count);
    if (pr != FX_OK) {
        fx_card_boot_release(0, entries);
        return pr;
    }
    int changed = 0;
    for (uint32_t i = 0u; i < count; ++i) {
        const FxBootMenuCacheEntry *e = &entries[i];
        if ((e->flags & (uint32_t)FX_BPKG_MENU_FLAG_HAS_MENU) == 0u) continue;
        if (!z63_menu2_place_supported(e->place)) continue;
        if (!id_valid(e->row_id)) continue;
        if (!mod_id_present(e->mod_id, present_ids, present_count)) continue;
        uint32_t code = z63_feature_code_for_manifest_id(e->feature_id);
        if (!code || code >= Z63_MENU2_GATE_BASE || z63_feature_is_retired(code)) continue;
        /* Never duplicate a live plugin row or an already-cached row. */
        int exists = 0;
        for (uint32_t s = 0u; s < Z63_MENU2_ROWS; ++s) {
            if (port->menu2.slots[s].in_use && id_equal(port->menu2.slots[s].id, e->row_id)) {
                exists = 1;
                break;
            }
        }
        if (exists) continue;
        FxZ63Menu2Slot *slot = 0;
        for (uint32_t s = 0u; s < Z63_MENU2_ROWS && !slot; ++s)
            if (!port->menu2.slots[s].in_use)
                slot = &port->menu2.slots[s];
        if (!slot) break;
        uint32_t ext = UINT32_MAX;
        if (e->place == FX_Z63_MENU_PLACE_NATIVE_SETUP) {
            for (uint32_t k = 0u; k < Z63_GATE_MAX_FEATURES; ++k)
                if (!port->ext_rows[k].in_use) { ext = k; break; }
            if (ext == UINT32_MAX) continue;
        }
        uint32_t idx = (uint32_t)(slot - port->menu2.slots);
        wipe_slot(slot);
        slot->in_use = 1u;
        slot->owner = 0u;
        slot->gate_code = code;
        slot->ext_slot = ext;
        slot->text_slot = idx;
        slot->place = e->place;
        slot->control = FX_Z63_MENU2_CONTROL_TOGGLE;
        slot->order = (uint32_t)e->order;
        slot->visible = 1u;
        slot->enabled = 1u;
        slot->option_count = 0u;
        slot->value = (FX_WEAK_HOOK_PRESENT(fx_z63_fenestra_gate_feature_enabled) &&
                       fx_z63_fenestra_gate_feature_enabled(port, code)) ? 1u : 0u;
        memcpy(slot->id, e->row_id, FX_Z63_MENU2_ID_BYTES);
        for (uint32_t k = 0u; k < FX_Z63_MENU2_TEXT_UTF16; ++k) {
            slot->title[0][k] = e->title_zh[k];
            slot->title[1][k] = e->title_en[k];
        }
        for (uint32_t k = 0u; k < FX_Z63_MENU2_HELP_UTF16; ++k) {
            slot->help[0][k] = e->help_zh[k];
            slot->help[1][k] = e->help_en[k];
        }
        memcpy(s_cached_mod_id[idx], e->mod_id, FX_BPKG_MENU_MOD_BYTES);
        project_ext(port, slot);
        changed = 1;
    }
    fx_card_boot_release(0, entries);
    if (changed)
        fx_z63_menu_sync_projection(port);
    return FX_OK;
}

int z63_menu2_gate_lookup(FxZ63PortState *port, const char *id, uint32_t *id_code)
{
    if (!port || !id || !id_code)
        return 0;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        const FxZ63Menu2Slot *slot = &port->menu2.slots[i];
        if (slot->in_use && slot->gate_code && id_equal(slot->id, id)) {
            *id_code = slot->gate_code;
            return 1;
        }
    }
    return 0;
}

FxResult z63_menu2_list_set(FxZ63PortState *port, uint32_t handle,
                            const FxZ63Menu2ListChunk *chunk)
{
    if (!chunk || chunk->reserved || chunk->total > FX_Z63_MENU2_LIST_MAX ||
        chunk->count > FX_Z63_MENU2_LIST_CHUNK)
        return FX_ARGUMENT;
    FxZ63Menu2Slot *slot = z63_menu2_slot(port, handle);
    if (!slot)
        return FX_STALE;
    if (slot->control != FX_Z63_MENU2_CONTROL_LIST)
        return FX_ARGUMENT;
    if (chunk->total == 0u) {
        if (chunk->offset || chunk->count)
            return FX_ARGUMENT;
        list_release_slot(slot->text_slot);
        slot->value = FX_Z63_MENU2_LIST_NO_SELECTION;
        z63_menu2_sync(port);
        return FX_OK;
    }
    if (chunk->offset > chunk->total || chunk->count > chunk->total - chunk->offset)
        return FX_ARGUMENT;
    if (chunk->selected != FX_Z63_MENU2_LIST_NO_SELECTION && chunk->selected >= chunk->total)
        return FX_ARGUMENT;
    for (uint32_t i = 0u; i < chunk->count; ++i) {
        if (!text_ok(chunk->labels[i], FX_Z63_MENU2_LIST_LABEL_UTF16,
                     FX_Z63_MENU2_LIST_LABEL_UTF16 - 1u, 0))
            return FX_ARGUMENT;
    }
    list_lock();
    FxZ63Menu2ListBuf *buf = list_find_locked(slot->text_slot);
    if (!buf) {
        for (uint32_t i = 0u; i < MENU2_LIST_POOL; ++i)
            if (!s_list_pool[i].in_use) { buf = &s_list_pool[i]; break; }
        if (!buf) { list_unlock(); return FX_BUDGET; }
        buf->slot_index = slot->text_slot;
        buf->in_use = 1u;
    }
    if (!buf->labels) {
        uint32_t bytes = FX_Z63_MENU2_LIST_MAX * FX_Z63_MENU2_LIST_LABEL_UTF16 * (uint32_t)sizeof(uint16_t);
        buf->labels = (uint16_t (*)[FX_Z63_MENU2_LIST_LABEL_UTF16])fx_card_boot_allocate(0, bytes);
        if (!buf->labels) {
            memset(buf, 0, sizeof(*buf));
            list_unlock();
            return FX_BUDGET;
        }
        memset(buf->labels, 0, bytes);
    }
    if (chunk->offset == 0u && chunk->total < buf->total) {
        for (uint32_t i = chunk->total; i < buf->total; ++i)
            memset(buf->labels[i], 0, sizeof(buf->labels[i]));
    }
    for (uint32_t i = 0u; i < chunk->count; ++i)
        memcpy(buf->labels[chunk->offset + i], chunk->labels[i], sizeof(buf->labels[0]));
    buf->total = chunk->total;
    int pending = slot->event_count > 0u;
    if (!pending) {
        buf->selected = chunk->selected;
        slot->value = chunk->selected;
    }
    list_unlock();
    z63_menu2_sync(port);
    return FX_OK;
}

FxResult z63_menu2_list_clear(FxZ63PortState *port, uint32_t handle)
{
    FxZ63Menu2Slot *slot = z63_menu2_slot(port, handle);
    if (!slot)
        return FX_STALE;
    if (slot->control != FX_Z63_MENU2_CONTROL_LIST)
        return FX_ARGUMENT;
    list_release_slot(slot->text_slot);
    slot->value = FX_Z63_MENU2_LIST_NO_SELECTION;
    z63_menu2_sync(port);
    return FX_OK;
}

int z63_menu2_list_info(FxZ63PortState *port, FxZ63Menu2Slot *slot,
                        uint32_t *total, uint32_t *selected)
{
    if (total) *total = 0u;
    if (selected) *selected = FX_Z63_MENU2_LIST_NO_SELECTION;
    if (!port || !slot || !slot->in_use || slot->control != FX_Z63_MENU2_CONTROL_LIST)
        return 0;
    list_lock();
    FxZ63Menu2ListBuf *buf = list_find_locked(slot->text_slot);
    int ok = buf && buf->labels && buf->total > 0u;
    if (ok) {
        if (total) *total = buf->total;
        if (selected) *selected = buf->selected;
    }
    list_unlock();
    return ok;
}

void z63_menu2_list_activate(FxZ63PortState *port, FxZ63Menu2Slot *slot,
                             uint32_t page, uint32_t page_count)
{
    (void)port;
    s_list_page_offset = 0u;
    s_list_page_count = 0u;
    s_list_prev_buf[0] = 0u;
    s_list_next_buf[0] = 0u;
    if (!slot || !slot->in_use || slot->control != FX_Z63_MENU2_CONTROL_LIST)
        return;
    list_lock();
    FxZ63Menu2ListBuf *buf = list_find_locked(slot->text_slot);
    if (buf && buf->labels && buf->total > 0u) {
        uint32_t per = buf->total <= FX_NATIVE_ROWS ? buf->total : MENU2_LIST_PAGE_CAP;
        uint32_t pages = (buf->total + per - 1u) / per;
        if (page >= pages) page = pages - 1u;
        uint32_t start = page * per;
        uint32_t count = buf->total - start;
        if (count > per) count = per;
        if (count > MENU2_LIST_PAGE_CAP) count = MENU2_LIST_PAGE_CAP;
        s_list_page_offset = start;
        s_list_page_count = count;
        for (uint32_t i = 0u; i < count; ++i)
            memcpy(s_list_page_labels[i], buf->labels[start + i], sizeof(s_list_page_labels[i]));
        if (pages > 1u) {
            list_format_pager(s_list_prev_buf, 16u, '<', page, pages);
            list_format_pager(s_list_next_buf, 16u, '>', page, pages);
        }
        (void)page_count;
    }
    list_unlock();
}

uint32_t z63_menu2_list_select(FxZ63PortState *port, FxZ63Menu2Slot *slot,
                               uint32_t index)
{
    if (!port || !slot || !slot->in_use || !slot->visible || !slot->enabled)
        return 0u;
    if (!atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire))
        return 0u;
    if (slot->control != FX_Z63_MENU2_CONTROL_LIST || fx_z63_item51_record_busy())
        return 0u;
    list_lock();
    FxZ63Menu2ListBuf *buf = list_find_locked(slot->text_slot);
    if (!buf || index >= buf->total) {
        list_unlock();
        return 0u;
    }
    /* Coalesce consecutive list selections so a slow plugin poll never
     * replays stale intermediate items or drops the newest pick. */
    if (slot->event_count > 0u) {
        uint32_t last = (slot->event_head + slot->event_count - 1u) % Z63_MENU2_EVENTS;
        if (slot->events[last].event == FX_Z63_MENU2_CONTROL_LIST) {
            slot->events[last].value = index;
            buf->selected = index;
            slot->value = index;
            list_unlock();
            return 1u;
        }
    }
    if (slot->event_count >= Z63_MENU2_EVENTS) {
        list_unlock();
        return 0u;
    }
    uint32_t at = (slot->event_head + slot->event_count) % Z63_MENU2_EVENTS;
    slot->events[at].event = FX_Z63_MENU2_CONTROL_LIST;
    slot->events[at].value = index;
    ++slot->event_count;
    buf->selected = index;
    slot->value = index;
    list_unlock();
    return 1u;
}
