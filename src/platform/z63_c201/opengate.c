#include "opengate.h"
#include "fenestra_weak.h"
#include "item51.h"
#include "menu_layout.h"
#include "port.h"
#include "fenestra_memory.h"
#include "sdk_services/z63_menu_declare.h"
#include "../../card_boot_native.h"

#include <stdatomic.h>

extern uint32_t fx_z63_menu_file_type(void);
extern int fx_z63_record_h265_active(void);
FX_WEAK_DECL(int, fx_z63_menu_register_page_override, (uint32_t, FxZ63PageOverrideFn));
FX_WEAK_DECL(FxNativePage *, fx_z63_page_original, (uint32_t, uint32_t));
FX_WEAK_DECL(void *, fx_card_boot_allocate, (void *, uint32_t));

#define OG_FRAME_PAGE_ADDRESS UINT64_C(0xa02909450)
#define OG_FRAME_DESCRIPTOR UINT64_C(0xa028cb270)
#define OG_FRAME_HEADER UINT64_C(0x43cb6138)
#define OG_FRAME_ROWS_ADDRESS UINT64_C(0x43cb628c)
#define OG_FRAME_EVENTS_ADDRESS UINT64_C(0x43cb7860)
#define OG_FRAME_CALLBACKS UINT64_C(0xa028f5900)
#define OG_FRAME_PAGE_ID 0x118u

typedef struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[FX_Z63_FRAME_ROWS];
    uintptr_t events[FX_Z63_FRAME_ROWS];
    uint32_t installed;
} OgFramePage;

static OgFramePage *s_og_frame_page;

extern uint64_t fx_z63_og_stock_row_state(uint64_t, uint64_t, uint64_t, uint64_t,
                                          uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_cursor(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_mark(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_lookup(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_plan(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_nraw_header(uint64_t, uint64_t, uint64_t, uint64_t,
                                            uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_applier(uint64_t, uint64_t, uint64_t, uint64_t,
                                        uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_dims(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_memcpy(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_leaf_eb40(uint64_t, uint64_t, uint64_t, uint64_t,
                                          uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_leaf_ebc0(uint64_t, uint64_t, uint64_t, uint64_t,
                                          uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_leaf_ec38(uint64_t, uint64_t, uint64_t, uint64_t,
                                          uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_leaf_ee00(uint64_t, uint64_t, uint64_t, uint64_t,
                                          uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_classify(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);

#define OG_REC6 ((uintptr_t)UINT64_C(0xA0298ECA0))
#define OG_REC4 ((uintptr_t)UINT64_C(0xA0298EEBC))
#define OG_BLOCK_STOCK ((uintptr_t)UINT64_C(0xA02BC8090))
#define OG_BLOCK_OPEN ((uintptr_t)UINT64_C(0xA02BC8070))
#define OG_RECORD_BLOCK_OFF 0x202u
#define OG_NRAW_BUFFER_SIZE 0x400u

/* Stock words the latch rule reads (C2.01 facts, verified against the image).
 * The size/rate SETTING_GET slots come from the stock resolver 0x41006700
 * replayed on the image: group table 0x440D9F28, entry table 0x440BF1F8. The
 * N-RAW pair matches the values z63patch proved by getter replay. */
#define OG_SLOT_FILE_TYPE ((uintptr_t)UINT64_C(0xA03F0EEE0)) /* 4 422, 5 RAW, 6 N-RAW */
#define OG_SLOT_KEY_0F4E ((uintptr_t)UINT64_C(0xA03F0F110))  /* N-RAW size: 6 or 4 */
#define OG_SLOT_KEY_0F50 ((uintptr_t)UINT64_C(0xA03F0F118))  /* N-RAW rate: 4..8 */
/* ProRes start request words the stock type front end 0x40D229F0 admits:
 * ProRes 422 takes both in 1..3, ProRes RAW both in 3..5. The latch reads
 * the same words with the same test, so it never follows a start stock
 * would itself refuse. */
#define OG_PRORES_SIZE ((uintptr_t)UINT64_C(0xA03324D74))
#define OG_PRORES_RATE ((uintptr_t)UINT64_C(0xA03324D70))
#define OG_MOVIE_WORD ((uintptr_t)UINT64_C(0xA048BB160))     /* 1: movie recording ready */
#define OG_PIPE_STATE ((uintptr_t)UINT64_C(0xA03D42100))     /* live-view pipeline: 2 running */
#define OG_PIPE_CLASS ((uintptr_t)UINT64_C(0xA03D42108))     /* pipeline class, movie 6..11 */
#define OG_MOVIE_WORK ((uintptr_t)UINT64_C(0xA03324CE0))     /* recording in progress */
#define OG_MOVIE_OUT ((uintptr_t)UINT64_C(0xA03324DC8))      /* outstanding movie work */
#define OG_SENS_COPY1 ((uintptr_t)UINT64_C(0xA04AFCA40))
#define OG_SENS_COPY2 ((uintptr_t)UINT64_C(0xA04AFCA5C))

/* The ten geometry table words og_sync exchanges. Each only ever moves between
 * its stock and open value; a word holding neither is FOREIGN and puts the
 * whole set back to stock. */
typedef struct {
    uintptr_t address;
    uint16_t stock, open;
    uint8_t kind; /* 0: either, 4: 4K only, 6: 6K only */
} OgSyncWord;

static const OgSyncWord OG_SYNC[] = {
    {UINT64_C(0xA02BC7944), 3432u, 4040u, 0u}, /* RAW stream source rows, area 3 */
    {UINT64_C(0xA02BC7970), 3432u, 4040u, 0u}, /* readout rows, area 3 */
    {UINT64_C(0xA0298EEBE), 3432u, 4038u, 4u}, /* 4K reduction record input rows */
    {UINT64_C(0xA0298F05A), 3432u, 4038u, 4u}, /* 4K vertical block input rows */
    {UINT64_C(0xA0298F0B0), 2288u, 2692u, 4u}, /* 4K vertical block output rows */
    {UINT64_C(0xA02BC820E), 3432u, 4040u, 0u}, /* size function rectangle rows */
    {UINT64_C(0xA02BC80F2), 3402u, 4032u, 6u}, /* 6K active rows */
    {UINT64_C(0xA02BC80FA), 14u, 4u, 6u},      /* 6K active top */
    {UINT64_C(0xA02BC8112), 2268u, 2688u, 4u}, /* 4K active rows */
    {UINT64_C(0xA02BC811A), 10u, 2u, 4u},      /* 4K active top */
};

/* Host fixtures set the base so every stock address lands in a private buffer;
 * on target it stays 0 and the stock addresses are used directly. */
uintptr_t fx_z63_opengate_host_base;
const OgSyncWord *fx_z63_opengate_sync_table = OG_SYNC;
static atomic_flag og_fix_lock = ATOMIC_FLAG_INIT;

static uintptr_t og_addr(uintptr_t address) {
    /* Host fixtures only: the fixed stock words this file names all lie in
     * 0xA02980000..0xA04B00000 (records, geometry tables, slot keys, movie
     * words, sensor copies), so that span is redirected into the fixture
     * buffer; pointers a caller hands in are used as they are. */
    return fx_z63_opengate_host_base && address >= UINT64_C(0xA02980000) &&
                   address < UINT64_C(0xA04B00000)
               ? fx_z63_opengate_host_base + (address - UINT64_C(0xA02980000))
               : address;
}

static uint16_t og_ld16(uintptr_t address) {
    return *(const volatile uint16_t *)og_addr(address);
}

static uint32_t og_ld32(uintptr_t address) {
    return *(const volatile uint32_t *)og_addr(address);
}

static void og_st16(uintptr_t address, uint16_t value) {
    *(volatile uint16_t *)og_addr(address) = value;
}

/* ---- published policy store ------------------------------------------- */

static void og_policy_store(FxZ63PortState *port, const FxZ63OpenGatePolicy *p) {
    FxZ63OpenGateHook *hook = &port->opengate_hook;
    const uint32_t *src = (const uint32_t *)p;
    const uint32_t count = (uint32_t)(sizeof(*p) / sizeof(uint32_t));
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_relaxed);
    if (sequence >= UINT32_MAX - 2u)
        sequence = 0u;
    atomic_store_explicit(&hook->sequence, sequence + 1u, memory_order_release);
    for (uint32_t i = 0u; i < count; ++i)
        atomic_store_explicit(&hook->words[i], src[i], memory_order_relaxed);
    atomic_store_explicit(&hook->valid, 1u, memory_order_relaxed);
    atomic_store_explicit(&hook->sequence, sequence + 2u, memory_order_release);
}

static void og_policy_clear(FxZ63PortState *port) {
    FxZ63OpenGateHook *hook = &port->opengate_hook;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_relaxed);
    if (sequence >= UINT32_MAX - 2u)
        sequence = 0u;
    atomic_store_explicit(&hook->sequence, sequence + 1u, memory_order_release);
    atomic_store_explicit(&hook->valid, 0u, memory_order_relaxed);
    atomic_store_explicit(&hook->owner, 0u, memory_order_release);
    atomic_store_explicit(&hook->generation, 0u, memory_order_release);
    atomic_store_explicit(&hook->detached, 0u, memory_order_release);
    atomic_store_explicit(&hook->lease, 0u, memory_order_release);
    atomic_store_explicit(&hook->sequence, sequence + 2u, memory_order_release);
}

/* One copy attempt: a hook that races a policy write fails closed for that
 * call and reads the new policy on the next one. */
static int og_policy_load(const FxZ63PortState *port, FxZ63OpenGatePolicy *out) {
    if (!port || !out)
        return 0;
    const FxZ63OpenGateHook *hook = &port->opengate_hook;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    if (!sequence || (sequence & 1u) ||
        !atomic_load_explicit(&hook->valid, memory_order_acquire) ||
        atomic_load_explicit(&hook->detached, memory_order_acquire))
        return 0;
    uint32_t *dst = (uint32_t *)out;
    const uint32_t count = (uint32_t)(sizeof(*out) / sizeof(uint32_t));
    for (uint32_t i = 0u; i < count; ++i)
        dst[i] = atomic_load_explicit(&hook->words[i], memory_order_relaxed);
    atomic_thread_fence(memory_order_acquire);
    return atomic_load_explicit(&hook->sequence, memory_order_acquire) == sequence &&
           !atomic_load_explicit(&hook->detached, memory_order_acquire);
}

static int og_policy_ready(const FxZ63PortState *port) {
    if (!port)
        return 0;
    const FxZ63OpenGateHook *hook = &port->opengate_hook;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    if (!sequence || (sequence & 1u) ||
        !atomic_load_explicit(&hook->valid, memory_order_acquire) ||
        atomic_load_explicit(&hook->detached, memory_order_acquire))
        return 0;
    atomic_thread_fence(memory_order_acquire);
    return atomic_load_explicit(&hook->sequence, memory_order_acquire) == sequence &&
           !atomic_load_explicit(&hook->detached, memory_order_acquire);
}

/* Only checks that keep the hooks in bounds: reserved words must be zero,
 * the classifier range ordered, and the frame-row add cannot wrap. */
static int og_policy_valid(const FxZ63OpenGatePolicy *p) {
    if (!p)
        return 0;
    if (p->reserved[0] || p->reserved[1] || p->reserved[2] || p->reserved[3])
        return 0;
    if (p->classify_first > p->classify_last)
        return 0;
    if (p->frame_map_count > 14u)
        return 0;
    for (uint32_t i = 0u; i < p->frame_map_count; ++i) {
        const FxZ63OpenGateRowMap *m = &p->frame_maps[i];
        if (m->pad || m->index >= FX_Z63_FRAME_ROWS || m->twin_index >= FX_Z63_FRAME_ROWS)
            return 0;
    }
    return p->frame_add && p->frame_add <= 0x100u &&
           p->frame8_first <= p->frame8_last &&
           p->frame10_first <= p->frame10_last &&
           p->frame8_last <= UINT32_MAX - p->frame_add &&
           p->frame10_last <= UINT32_MAX - p->frame_add;
}

int fx_z63_opengate_policy_snapshot(FxZ63OpenGatePolicy *out) {
    FxZ63PortState *port = fx_z63_port_state();
    return port && og_policy_load(port, out);
}

static int og_rate_allowed_policy(const FxZ63OpenGatePolicy *p, uint32_t file_type,
                                  uint32_t kind, uint32_t rate) {
    if (!p || rate >= 32u) return 0;
    uint32_t bit = 1u << rate;
    if (file_type == p->file_nraw) {
        if (kind == FX_Z63_NRAW_OPENGATE_6K) return (p->rate_nraw_6k_mask & bit) != 0u;
        if (kind == FX_Z63_NRAW_OPENGATE_4K) return (p->rate_nraw_4k_mask & bit) != 0u;
        return 0;
    }
    if (file_type == p->file_prores_422) {
        if (!FX_Z63_OPEN_GATE_PRORES_422) return 0;
        if (kind == FX_Z63_NRAW_OPENGATE_6K) return (p->rate_p422_6k_mask & bit) != 0u;
        if (kind == FX_Z63_NRAW_OPENGATE_4K) return (p->rate_p422_4k_mask & bit) != 0u;
        return 0;
    }
    if (file_type == p->file_prores_raw) {
        if (kind == FX_Z63_NRAW_OPENGATE_6K) return (p->rate_praw_6k_mask & bit) != 0u;
        if (kind == FX_Z63_NRAW_OPENGATE_4K) return (p->rate_praw_4k_mask & bit) != 0u;
        return 0;
    }
    if ((file_type == p->file_h265_8 || file_type == p->file_h265_10) &&
        kind == FX_Z63_H265_OPENGATE)
        return (p->rate_h265_mask & bit) != 0u;
    return 0;
}

int fx_z63_opengate_policy_rate_allowed(uint32_t file_type, uint32_t kind, uint32_t rate) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63OpenGatePolicy p;
    if (!port || !og_policy_load(port, &p)) return 0;
    return og_rate_allowed_policy(&p, file_type, kind, rate);
}

static OgFramePage *og_frame_owned(void *context) {
    if (!s_og_frame_page || !s_og_frame_page->installed || !context)
        return 0;
    if (*(const volatile uintptr_t *)((const uint8_t *)context + 0x50u) !=
        (uintptr_t)&s_og_frame_page->descriptor)
        return 0;
    return s_og_frame_page;
}

static int og_frame_row_allowed(void *context, uint32_t index) {
    OgFramePage *fp = og_frame_owned(context);
    FxZ63PortState *port = fx_z63_port_state();
    if (!fp || !port || index >= FX_Z63_FRAME_ROWS)
        return 0;
    return fx_z63_item51_opengate_row_allowed(port, fx_z63_menu_file_type(),
                                               fp->rows[index].word[6]);
}

static uint32_t og_frame_map_id(void *context, uint32_t id) {
    OgFramePage *fp = og_frame_owned(context);
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63OpenGatePolicy p;
    if (!fp || !port || !og_policy_load(port, &p))
        return id;
    uint32_t file_type = fx_z63_menu_file_type();
    uint32_t kind = 0u, rate = 0u;
    if (!fx_z63_item51_opengate(port, file_type, &kind, &rate))
        return id;
    if (kind == FX_Z63_H265_OPENGATE) {
        if (file_type == p.file_h265_8 && id >= p.frame8_first + p.frame_add &&
            id <= p.frame8_last + p.frame_add &&
            rate == FX_Z63_NRAW_RATE_30 + id - (p.frame8_first + p.frame_add))
            return p.frame8_first + rate - FX_Z63_NRAW_RATE_30;
        if (file_type == p.file_h265_10 && id >= p.frame10_first + p.frame_add &&
            id <= p.frame10_last + p.frame_add &&
            rate == FX_Z63_NRAW_RATE_30 + id - (p.frame10_first + p.frame_add))
            return p.frame10_first + rate - FX_Z63_NRAW_RATE_30;
        return id;
    }
    if (id >= 0x3201u && id <= 0x3205u) {
        if (kind == FX_Z63_NRAW_OPENGATE_6K &&
            rate == FX_Z63_NRAW_RATE_59_94 + id - 0x3201u)
            return fx_z63_item51_opengate_row_id(kind, rate);
    } else if (id >= 0x3206u && id <= 0x320au) {
        if (kind == FX_Z63_NRAW_OPENGATE_4K &&
            rate == FX_Z63_NRAW_RATE_59_94 + id - 0x3206u)
            return fx_z63_item51_opengate_row_id(kind, rate);
    }
    return id;
}

static FxNativePage *og_frame_page_override(FxZ63PortState *port, uint32_t page_id) {
    if (!port || page_id != OG_FRAME_PAGE_ID || !FX_WEAK_HOOK_PRESENT(fx_z63_page_original))
        return 0;
    if (!fx_z63_item51_opengate_available(port, fx_z63_menu_file_type()))
        return 0;
    FxZ63OpenGatePolicy p;
    if (!og_policy_load(port, &p) || !p.frame_map_count)
        return 0;
    if (s_og_frame_page && s_og_frame_page->installed)
        return &s_og_frame_page->page;
    FxNativePage *stock = fx_z63_page_original(2u, OG_FRAME_PAGE_ID);
    if (!stock || stock->identity != UINT32_C(0x01180002))
        return 0;
#if defined(__aarch64__)
    if ((uintptr_t)stock != OG_FRAME_PAGE_ADDRESS ||
        stock->descriptor != OG_FRAME_DESCRIPTOR ||
        stock->callbacks != OG_FRAME_CALLBACKS)
        return 0;
#endif
    const FxNativeDescriptor *sd = (const FxNativeDescriptor *)(uintptr_t)stock->descriptor;
    if (!sd || sd->flags != UINT32_C(0x80001008) || sd->count != FX_Z63_FRAME_ROWS ||
        !sd->rows || !sd->events)
        return 0;
#if defined(__aarch64__)
    if (sd->header != OG_FRAME_HEADER || sd->rows != OG_FRAME_ROWS_ADDRESS ||
        sd->events != OG_FRAME_EVENTS_ADDRESS)
        return 0;
#endif
    if (!s_og_frame_page) {
        if (!FX_WEAK_HOOK_PRESENT(fx_card_boot_allocate)) return 0;
        s_og_frame_page = (OgFramePage *)fx_card_boot_allocate(0, (uint32_t)sizeof(OgFramePage));
        if (!s_og_frame_page) return 0;
        memset(s_og_frame_page, 0, sizeof(*s_og_frame_page));
    }
    OgFramePage *fp = s_og_frame_page;
    memcpy(fp->rows, (const void *)(uintptr_t)sd->rows, sizeof(fp->rows));
    memcpy(fp->events, (const void *)(uintptr_t)sd->events, sizeof(fp->events));
    FxZ63RowRemap maps[14];
    for (uint32_t i = 0u; i < p.frame_map_count; ++i) {
        maps[i].index = p.frame_maps[i].index;
        maps[i].twin_index = p.frame_maps[i].twin_index;
        maps[i].expected_id = p.frame_maps[i].expected_id;
        maps[i].twin_id = p.frame_maps[i].twin_id;
        maps[i].text_id = p.frame_maps[i].text_id;
    }
    if (fx_z63_native_remap_rows(fp->rows, FX_Z63_FRAME_ROWS,
                                 maps, p.frame_map_count) != FX_OK)
        return 0;
    fp->page = *stock;
    fp->descriptor = *sd;
    fp->descriptor.rows = (uintptr_t)fp->rows;
    fp->descriptor.events = (uintptr_t)fp->events;
    fp->page.descriptor = (uintptr_t)&fp->descriptor;
    fp->installed = 1u;
    return &fp->page;
}

static void og_bytes_copy(void *dst, const void *src, uint32_t bytes) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (uint32_t i = 0u; i < bytes; ++i)
        d[i] = s[i];
}

uint32_t fx_z63_opengate_policy_revision(FxZ63PortState *port) {
    return port ? atomic_load_explicit(&port->opengate_hook.revision,
                                       memory_order_acquire)
                : 0u;
}

static uint32_t og_revision_bump(FxZ63PortState *port) {
    uint32_t revision = fx_z63_opengate_policy_revision(port);
    if (revision != UINT32_MAX)
        revision += 1u;
    atomic_store_explicit(&port->opengate_hook.revision, revision, memory_order_release);
    return revision;
}

static uint32_t og_plan_path(uintptr_t spec, const FxZ63OpenGatePolicy *p) {
    if (!spec || og_ld32(spec + 4u) != p->plan_area)
        return 0u;
    uint32_t type = og_ld32(spec);
    uint32_t bit = type < 32u ? 1u << type : 0u;
    if (bit & p->plan_6k_mask)
        return FX_Z63_NRAW_OPENGATE_6K;
    if (bit & p->plan_4k_mask)
        return FX_Z63_NRAW_OPENGATE_4K;
    return 0u;
}

static int og_block_known(uintptr_t dst, uintptr_t stock, uintptr_t open) {
    for (uint32_t off = 0u; off < 16u; off += 2u) {
        uint16_t value = og_ld16(dst + off);
        if (value != og_ld16(stock + off) && value != og_ld16(open + off))
            return 0;
    }
    return 1;
}

static void og_put_block(uintptr_t to, uintptr_t from) {
    for (uint32_t off = 0u; off < 16u; off += 2u)
        og_st16(to + off, og_ld16(from + off));
}

static int og_row_mixed(uintptr_t address) {
    uint16_t value = og_ld16(address);
    return value == 3432u || value == 4040u;
}

/* 1 when the 6K record is safe to patch: the right width and every patched
 * field at its stock or open value (another core may be mid-way through
 * either). */
static int og_rec6_known(void) {
    return og_ld16(OG_REC6 + 6u) == 6064u && og_row_mixed(OG_REC6 + 2u) &&
           og_row_mixed(OG_REC6 + 0x19Eu) && og_row_mixed(OG_REC6 + 0x1F4u) &&
           og_block_known(OG_REC6 + OG_RECORD_BLOCK_OFF, OG_BLOCK_STOCK, OG_BLOCK_OPEN);
}

static void og_rec6_rows(uint16_t value) {
    og_st16(OG_REC6 + 2u, value);
    og_st16(OG_REC6 + 0x19Eu, value);
    og_st16(OG_REC6 + 0x1F4u, value);
}

int fx_z63_opengate_fix_plan_record(uintptr_t record, uintptr_t stock_block,
                                    uintptr_t open_block, uint32_t kind) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!record || !stock_block || !open_block || !port || !og_policy_ready(port) ||
        (kind != FX_Z63_NRAW_OPENGATE_4K && kind != FX_Z63_NRAW_OPENGATE_6K))
        return 0;
    if (!og_block_known(record + OG_RECORD_BLOCK_OFF, stock_block, open_block))
        return 0;
    /* Stock writes the 6K record's three row fields with one value; keep that
     * invariant. The 4K branch of the stock plan copies only the block: its
     * rows are table words og_sync moves, never record fields. */
    if (kind == FX_Z63_NRAW_OPENGATE_6K) {
        if (record != OG_REC6 || !og_rec6_known()) return 0;
        og_rec6_rows(4040u);
    }
    og_put_block(record + OG_RECORD_BLOCK_OFF, open_block);
    return 1;
}

static uint32_t og_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t og_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t og_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void og_put_le16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static uint32_t og_fourcc(const uint8_t *p) {
    return og_be32(p);
}

#define OG_FOURCC(a, b, c, d) \
    (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static uint32_t og_ifd_type_size(uint16_t type) {
    if (type == 1u || type == 2u || type == 6u || type == 7u) return 1u;
    if (type == 3u || type == 8u) return 2u;
    if (type == 4u || type == 9u || type == 11u) return 4u;
    if (type == 5u || type == 10u || type == 12u) return 8u;
    return 0u;
}

static int og_nraw_ifd(uint8_t *value, uint32_t bytes, uint32_t kind, uint8_t **out) {
    if (bytes < 3u || value[0] != 0u || value[1] != 'I' || value[2] != 'I')
        return 0;
    uint32_t pos = 3u;
    uint8_t *found = 0;
    while (pos < bytes) {
        if (bytes - pos < 8u) return 0;
        uint16_t tag = og_le16(value + pos);
        uint16_t type = og_le16(value + pos + 2u);
        uint32_t count = og_le32(value + pos + 4u);
        uint32_t unit = og_ifd_type_size(type);
        if (!unit || !count || count > OG_NRAW_BUFFER_SIZE ||
            unit > (bytes - pos - 8u) / count)
            return 0;
        uint32_t span = 8u + unit * count;
        if (tag == 0x45u) {
            if (found || type != 3u || count != 4u) return 0;
            found = value + pos + 8u;
        }
        pos += span;
    }
    if (!found || pos != bytes) return 0;
    uint16_t area = og_le16(found);
    uint16_t ratio = og_le16(found + 2u);
    uint16_t width = og_le16(found + 4u);
    uint16_t rows = og_le16(found + 6u);
    if (ratio != 4u) return 0;
    if (kind == FX_Z63_NRAW_OPENGATE_6K) {
        if (area != 6u || width != 6048u || rows != 3402u) return 0;
    } else {
        if (area != 4u || width != 4032u || rows != 2268u) return 0;
    }
    *out = found;
    return 1;
}

int fx_z63_opengate_fix_nraw_header(uintptr_t address, uint32_t kind) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!address || !port || !og_policy_ready(port) ||
        (kind != FX_Z63_NRAW_OPENGATE_4K &&
         kind != FX_Z63_NRAW_OPENGATE_6K))
        return 0;
    uint8_t *buf = (uint8_t *)og_addr(address);
    if (og_be32(buf) < OG_NRAW_BUFFER_SIZE ||
        og_fourcc(buf + 4u) != OG_FOURCC('N', 'R', 'A', 'W') ||
        og_be32(buf + 8u) != 12u ||
        og_fourcc(buf + 12u) != OG_FOURCC('N', 'R', 'F', 'M'))
        return 0;
    uint32_t fh = og_be32(buf + 0x14u);
    if (og_fourcc(buf + 0x18u) != OG_FOURCC('N', 'R', 'F', 'H') ||
        fh < 8u || fh > OG_NRAW_BUFFER_SIZE - 0x14u)
        return 0;
    uint32_t end = 0x14u + fh, pos = 0x1cu, seen = 0u;
    uint8_t *rows = 0, *ratio = 0, *ifd = 0;
    while (pos < end) {
        if (end - pos < 8u) return 0;
        uint32_t size = og_be32(buf + pos);
        if (size < 8u || size > end - pos) return 0;
        if (og_fourcc(buf + pos + 4u) == OG_FOURCC('N', 'R', 'M', 'T') &&
            size >= 12u) {
            uint32_t tag = og_be32(buf + pos + 8u);
            uint32_t value_len = size - 12u;
            uint8_t *value = buf + pos + 12u;
            if (tag == 0x01100101u) {
                uint16_t h;
                if ((seen & 1u) || value_len != 5u) return 0;
                h = (uint16_t)(((uint16_t)value[3] << 8) | value[4]);
                if (value[0] || value[1] || value[2] ||
                    h != (kind == 6u ? 3410u : 2276u))
                    return 0;
                rows = value;
                seen |= 1u;
            } else if (tag == 0x0190000bu) {
                uint8_t a = kind == 6u ? 6u : 4u;
                if ((seen & 2u) || value_len != 5u || value[0] != 0u ||
                    value[1] != a || value[2] != a || value[3] != 4u ||
                    value[4] != 4u)
                    return 0;
                ratio = value;
                seen |= 2u;
            } else if (tag == 0x02000001u) {
                if ((seen & 4u) || !og_nraw_ifd(value, value_len, kind, &ifd))
                    return 0;
                seen |= 4u;
            }
        }
        pos += size;
    }
    if (pos != end || seen != 7u) return 0;
    uint16_t open_rows = kind == 6u ? 4040u : 2692u;
    rows[3] = (uint8_t)(open_rows >> 8);
    rows[4] = (uint8_t)open_rows;
    if (kind == FX_Z63_NRAW_OPENGATE_4K) {
        if (ratio[1] != 4u) return 0;
        ratio[1] = 6u;
        ratio[2] = 6u;
        og_put_le16(ifd, 6u);
        og_put_le16(ifd + 6u, 2688u);
    } else {
        og_put_le16(ifd + 6u, 4032u);
    }
    return 1;
}

/* One writer at a time in the post-fix adapters. A writer that cannot take the
 * gate leaves the stock output alone and returns; it never waits on the
 * live-view path. */
static int og_fix_enter(void) {
    uint32_t spins = 0u;
    while (atomic_flag_test_and_set_explicit(&og_fix_lock, memory_order_acquire)) {
        if (++spins > 64u) return 0;
    }
    return 1;
}

static void og_fix_leave(void) {
    atomic_flag_clear_explicit(&og_fix_lock, memory_order_release);
}

static FxZ63Item51 *og_state(void) {
    FxZ63PortState *port = fx_z63_port_state();
    return port ? &port->item51 : 0;
}

static int og_running_movie(const FxZ63OpenGatePolicy *p) {
    uint32_t c = og_ld32(OG_PIPE_CLASS);
    return og_ld32(OG_PIPE_STATE) == p->pipe_running &&
           c >= p->pipe_class_first && c <= p->pipe_class_last;
}

/* THE reader rule: the latched kind while the plan it describes is in force
 * (readiness 1, or the plan mode while movie live view keeps running, e.g.
 * after a card pull), else 0. */
uint32_t fx_z63_opengate_plan_kind(void) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63Item51 *state = port ? &port->item51 : 0;
    FxZ63OpenGatePolicy p;
    if (!state || !og_policy_load(port, &p)) return 0u;
    uint32_t kind = atomic_load_explicit(&state->opengate_latch, memory_order_acquire);
    if (kind != FX_Z63_NRAW_OPENGATE_4K && kind != FX_Z63_NRAW_OPENGATE_6K) return 0u;
    /* The latch belongs to the movie file type it was raised for; once the
     * user leaves that type every reader goes stock, whatever the slots say. */
    if (atomic_load_explicit(&state->opengate_file_type, memory_order_acquire) !=
        og_ld32(OG_SLOT_FILE_TYPE))
        return 0u;
    uint32_t mode = atomic_load_explicit(&state->opengate_plan_mode, memory_order_acquire);
    if (og_ld32(OG_MOVIE_WORD) != p.movie_ready && !(mode && og_running_movie(&p))) return 0u;
    return kind;
}

/* Value for a size-function block tail: OPEN only when the latched plan kind
 * is `size` (0: either), else STOCK. Called by the tail adapters in
 * opengate_routes.S with the caller's registers already saved. */
uint64_t fx_z63_opengate_value(uint32_t stock, uint32_t open, uint32_t size) {
    uint32_t kind = fx_z63_opengate_plan_kind();
    return kind && (!size || size == kind) ? open : stock;
}

/* The stock words must still name the latched plan: the file type it was
 * raised for, its size slot equal to the kind, a 30/25/24p rate. Without
 * this a stale latch would follow a setting the user has already left. */
int fx_z63_opengate_slots_allow(uint32_t kind) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63Item51 *state = port ? &port->item51 : 0;
    FxZ63OpenGatePolicy p;
    if (!state || !og_policy_load(port, &p)) return 0;
    uint32_t file_type = atomic_load_explicit(&state->opengate_file_type, memory_order_acquire);
    uint32_t live_type = og_ld32(OG_SLOT_FILE_TYPE);
    if (live_type != file_type) return 0;
    uint32_t rate = 0u;
    if (file_type == p.file_nraw) {
        if (og_ld32(OG_SLOT_KEY_0F4E) != kind) return 0;
        rate = og_ld32(OG_SLOT_KEY_0F50);
    } else {
        /* ProRes: the plan kind comes from the stock plan path (checked by
         * the plan post-fix) and the menu choice; here only the stock
         * admission range is required. The rate is the menu's. */
        uint32_t base = file_type == p.file_prores_422 ? p.prores_422_base
                                                       : p.prores_raw_base;
        if (og_ld32(OG_PRORES_SIZE) - base > p.prores_request_span ||
            og_ld32(OG_PRORES_RATE) - base > p.prores_request_span)
            return 0;
        rate = atomic_load_explicit(&state->opengate_rate, memory_order_acquire);
    }
    return og_rate_allowed_policy(&p, file_type, kind, rate);
}

uint32_t fx_z63_opengate_latched_file_type(void) {
    FxZ63Item51 *state = og_state();
    return state ? atomic_load_explicit(&state->opengate_file_type, memory_order_acquire)
                 : 0u;
}

/* The one ProRes stock-row table: (file type, plan kind) -> the stock 16:9
 * row and the full-height frame. Shared by the rate-row rewrite, the
 * sample-description rewrite and the z63.opengate service so they cannot
 * drift. Returns 0 for any pair the port does not know. */
int fx_z63_opengate_prores_geometry(uint32_t file_type, uint32_t kind,
                                    uint32_t *stock_width, uint32_t *stock_height,
                                    uint32_t *open_height) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63OpenGatePolicy p;
    if (!stock_width || !stock_height || !open_height || !port ||
        !og_policy_load(port, &p))
        return 0;
    uint32_t idx = 4u;
    if (file_type == p.file_prores_422) {
        if (kind == FX_Z63_NRAW_OPENGATE_6K) idx = 0u;
        else if (kind == FX_Z63_NRAW_OPENGATE_4K) idx = 1u;
    } else if (file_type == p.file_prores_raw) {
        if (kind == FX_Z63_NRAW_OPENGATE_6K) idx = 2u;
        else if (kind == FX_Z63_NRAW_OPENGATE_4K) idx = 3u;
    }
    if (idx >= 4u || !p.prores_geom[idx][0] || !p.prores_geom[idx][1] ||
        !p.prores_geom[idx][2])
        return 0;
    *stock_width = p.prores_geom[idx][0];
    *stock_height = p.prores_geom[idx][1];
    *open_height = p.prores_geom[idx][2];
    return 1;
}

/* ProRes rate row under a latched plan: rewrite the stock row's height to
 * the plan's full height and report the rate scale. The row must still be
 * the stock 16:9 row of the plan's own width, so a row of another size,
 * a row already rewritten, or a stale latch leaves it alone. */
int fx_z63_opengate_prores_row(const volatile uint64_t *row, uint64_t *num,
                               uint64_t *den) {
    uint32_t kind = fx_z63_opengate_plan_kind();
    if (!kind || !row || !fx_z63_opengate_slots_allow(kind)) return 0;
    uint32_t file_type = fx_z63_opengate_latched_file_type();
    uint16_t width = (uint16_t)row[0], height = (uint16_t)(row[0] >> 16);
    uint32_t stock_w = 0u, stock_h = 0u, open = 0u;
    if (!fx_z63_opengate_prores_geometry(file_type, kind, &stock_w, &stock_h, &open) ||
        width != stock_w || height != stock_h)
        return 0;
    /* Bits 32..63 hold the frame-rate numerator: replace the height only. */
    *(volatile uint64_t *)row = (row[0] & ~UINT64_C(0xffff0000)) | ((uint64_t)open << 16);
    (void)atomic_fetch_add_explicit(
        &og_state()->prores_og_row_hits, 1u, memory_order_relaxed);
    *num = open;
    *den = stock_h;
    return 1;
}

/* Tables to `kind`. Every word is exchanged only between its stock and open
 * value; one that holds neither (FOREIGN) sends the whole set to stock.
 * Returns 1 when the set is clean. */
int fx_z63_opengate_sync(uint32_t kind) {
    int clean = 1;
    for (size_t i = 0u; i < sizeof(OG_SYNC) / sizeof(OG_SYNC[0]); ++i) {
        const OgSyncWord *word = &fx_z63_opengate_sync_table[i];
        uint16_t want = kind && (!word->kind || word->kind == kind) ? word->open : word->stock;
        uint16_t other = want == word->open ? word->stock : word->open;
        uint16_t value = og_ld16(word->address);
        if (value == want) continue;
        if (value == other) og_st16(word->address, want);
        if (og_ld16(word->address) != want) clean = 0;
    }
    if (!clean) {
        for (size_t i = 0u; i < sizeof(OG_SYNC) / sizeof(OG_SYNC[0]); ++i) {
            const OgSyncWord *word = &fx_z63_opengate_sync_table[i];
            if (og_ld16(word->address) == word->open) og_st16(word->address, word->stock);
        }
    }
    return clean;
}

#ifdef FX_HOT_RESUME
/* Power-off: a recording still being closed keeps its geometry. */
void fx_z63_opengate_detach(void) {
    if (!og_ld32(OG_MOVIE_WORK) && !og_ld32(OG_MOVIE_OUT)) (void)fx_z63_opengate_sync(0u);
}
#endif

static void og_latch(FxZ63Item51 *state, uint32_t kind, uint32_t mode) {
    /* A mode that goes off goes first and one that goes on goes last, so a
     * reader never sees the mode on with a half-written latch. */
    if (!mode)
        atomic_store_explicit(&state->opengate_plan_mode, 0u, memory_order_release);
    atomic_store_explicit(&state->opengate_latch, kind, memory_order_release);
    if (mode)
        atomic_store_explicit(&state->opengate_plan_mode, 1u, memory_order_release);
}

/* Restore the stock geometry and drop the policy once no recording is in
 * flight. Returns 1 when the hook was retired, 0 when restore must wait. */
static int og_policy_restore(FxZ63PortState *port) {
    if (!port)
        return 0;
    if (!atomic_load_explicit(&port->opengate_hook.detached, memory_order_acquire))
        return 0;
    if (og_ld32(OG_MOVIE_WORK) != 0u || og_ld32(OG_MOVIE_OUT) != 0u)
        return 0;
    if (!og_fix_enter())
        return 0;
    FxZ63Item51 *state = og_state();
    if (state)
        og_latch(state, 0u, 0u);
    atomic_thread_fence(memory_order_seq_cst);
    (void)fx_z63_opengate_sync(0u);
    if (FX_WEAK_HOOK_PRESENT(fx_z63_menu_register_page_override))
        (void)fx_z63_menu_register_page_override(OG_FRAME_PAGE_ID, 0);
    if (s_og_frame_page)
        s_og_frame_page->installed = 0u;
    og_policy_clear(port);
    og_fix_leave();
    return 1;
}

FxResult fx_z63_opengate_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                  uint64_t *cookie, const FxServiceRequest *q,
                                  FxServiceReply *a) {
    (void)cookie;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !owner)
        return FX_ARGUMENT;
    FxZ63OpenGateHook *hook = &port->opengate_hook;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (atomic_load_explicit(&hook->valid, memory_order_acquire) &&
            (atomic_load_explicit(&hook->lease, memory_order_acquire) != token ||
             atomic_load_explicit(&hook->owner, memory_order_acquire) != owner->owner ||
             atomic_load_explicit(&hook->generation, memory_order_acquire) !=
                 owner->generation))
            return FX_STALE;
        if (atomic_load_explicit(&hook->valid, memory_order_acquire)) {
            atomic_store_explicit(&hook->detached, 1u, memory_order_release);
            (void)og_policy_restore(port);
        }
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL)
        return FX_ARGUMENT;
    if (!q || !a || q->arg[3] || q->arg[2] != FX_Z63_OPENGATE_POLICY)
        return FX_ARGUMENT;
    a->bytes = 0u;
    FxZ63OpenGatePolicySet set;
    if (q->bytes != (uint32_t)sizeof(set))
        return FX_ARGUMENT;
    og_bytes_copy(&set, q->data, (uint32_t)sizeof(set));
    if (set.expected_revision != fx_z63_opengate_policy_revision(port))
        return FX_STALE;
    if (!og_policy_valid(&set.p))
        return FX_ARGUMENT;
    if (atomic_load_explicit(&hook->valid, memory_order_acquire) &&
        !atomic_load_explicit(&hook->detached, memory_order_acquire) &&
        (atomic_load_explicit(&hook->lease, memory_order_acquire) != token ||
         atomic_load_explicit(&hook->owner, memory_order_acquire) != owner->owner ||
         atomic_load_explicit(&hook->generation, memory_order_acquire) !=
             owner->generation))
        return FX_STALE;
    og_policy_store(port, &set.p);
    if (s_og_frame_page)
        s_og_frame_page->installed = 0u;
    if (FX_WEAK_HOOK_PRESENT(fx_z63_menu_register_page_override))
        (void)fx_z63_menu_register_page_override(OG_FRAME_PAGE_ID,
                                                 set.p.frame_map_count ? og_frame_page_override : 0);
    atomic_store_explicit(&hook->owner, owner->owner, memory_order_release);
    atomic_store_explicit(&hook->generation, owner->generation, memory_order_release);
    atomic_store_explicit(&hook->lease, token, memory_order_release);
    atomic_store_explicit(&hook->detached, 0u, memory_order_release);
    a->value[0] = og_revision_bump(port);
    return FX_OK;
}

/* 1 when the stock plan took a branch that writes a record (everything except
 * the fall-through at 0x4105D290), replicated from its jump table. The record
 * is rewritten on every such call, so the latch follows that call. */
static uint32_t og_plan_selects(uintptr_t spec, uint32_t flags,
                                const FxZ63OpenGatePolicy *p) {
    if (!spec) return 0u;
    uint32_t type = og_ld32(spec), area = og_ld32(spec + 4u);
    uint32_t bit = type < 32u ? 1u << type : 0u;
    if (bit & p->select_always_mask) return 1u;
    if (bit & p->select_ext_mask) {
        if (og_ld32(spec + 8u) >= p->select_ext_min)
            return area < 32u && ((p->select_ext_areas_mask >> area) & 1u) ? 1u : 0u;
        if (bit & p->select_noext_area4_mask)
            return area == p->plan_area ? 1u : 0u;
    } else if (bit & p->select_area4_mask) {
        return area == p->plan_area ? 1u : 0u;
    } else if (bit & p->select_area45_mask) {
        return (area == p->plan_area || area == p->plan_area + 1u) ? 1u : 0u;
    }
    return ((flags & p->select_flags_mask) != 0u &&
            area <= p->select_fallback_max_area) ? 1u : 0u;
}

uint64_t fx_z63_frame_row_state(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if ((uint32_t)a2 == 1u && og_frame_row_allowed((void *)(uintptr_t)a0,
                                                   (uint32_t)a1))
        a2 = 0u;
    return fx_z63_og_stock_row_state(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_frame_cursor(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    a1 = og_frame_map_id((void *)(uintptr_t)a0, (uint32_t)a1);
    return fx_z63_og_stock_cursor(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_frame_mark(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    a1 = og_frame_map_id((void *)(uintptr_t)a0, (uint32_t)a1);
    return fx_z63_og_stock_mark(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_frame_select(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t type = fx_z63_menu_file_type(), row = (uint32_t)a3;
    if (port)
        (void)fx_z63_item51_choose_opengate_row(port, type, row);
    FxZ63OpenGatePolicy p;
    if (port && og_policy_load(port, &p) &&
        ((type == p.file_h265_8 && row >= p.frame8_first && row <= p.frame8_last) ||
         (type == p.file_h265_10 && row >= p.frame10_first && row <= p.frame10_last)))
        a3 = (uint64_t)(row + p.frame_add);
    return fx_z63_og_stock_lookup(a0, a1, a2, a3, a4, a5, a6, a7);
}

/* Live-view applier call (0x40F681FC). Stock re-plans right after this call,
 * so the tables and the latch move here, before stock reads any geometry for
 * the new plan. Guard: nothing recording (both movie words 0). Readiness 1:
 * the latch follows the menu choice while the slots still name it. Readiness
 * not 1 with the plan mode on (card pulled or full): the lowering form, latch
 * first then tables. In every other case nothing is read or stored, and the
 * stock applier always runs with the caller's registers. */
uint64_t fx_z63_opengate_replan(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63Item51 *state = port ? &port->item51 : 0;
    if (port && atomic_load_explicit(&port->opengate_hook.detached,
                                     memory_order_acquire))
        (void)og_policy_restore(port);
    FxZ63OpenGatePolicy p;
    if (state && port && og_policy_load(port, &p) && !fx_z63_record_h265_active() &&
        !og_ld32(OG_MOVIE_WORK) && !og_ld32(OG_MOVIE_OUT) && og_fix_enter()) {
        uint32_t mode = atomic_load_explicit(&state->opengate_plan_mode, memory_order_acquire);
        if (og_ld32(OG_MOVIE_WORD) == p.movie_ready) {
            uint32_t want = 0u;
            (void)fx_z63_item51_opengate(port, og_ld32(OG_SLOT_FILE_TYPE), &want, 0);
            if (want && !fx_z63_opengate_slots_allow(want)) want = 0u;
            if (!fx_z63_opengate_sync(want)) {
                (void)fx_z63_opengate_sync(0u);
                want = 0u;
            }
            uint32_t latched = atomic_load_explicit(&state->opengate_latch, memory_order_acquire);
            if (latched != want || !mode) og_latch(state, want, 1u);
        } else if (mode) {
            og_latch(state, 0u, 0u);
            atomic_thread_fence(memory_order_seq_cst);
            (void)fx_z63_opengate_sync(0u);
        }
        og_fix_leave();
    }
    return fx_z63_og_stock_applier(a0, a1, a2, a3, a4, a5, a6, a7);
}

/* Plan function 0x4105D07C, both call sites. Runs per frame on two CPUs and
 * rewrites its record to stock on each call, so this re-applies the latch to
 * the record under the reader hold. It never decides open gate and never
 * lowers on a call the readers hold: a hold with no latch or another path is
 * left alone; no hold and a photo plan (no open-gate path) turns the plan mode
 * off and the tables to stock. */
uint64_t fx_z63_opengate_plan(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63Item51 *state = port ? &port->item51 : 0;
    if (port && atomic_load_explicit(&port->opengate_hook.detached,
                                     memory_order_acquire))
        (void)og_policy_restore(port);
    FxZ63OpenGatePolicy p;
    if (!state || !port || !og_policy_load(port, &p))
        return fx_z63_og_stock_plan(a0, a1, a2, a3, a4, a5, a6, a7);
    uintptr_t spec = (uintptr_t)a2;
    uint32_t selects = og_plan_selects(spec, (uint32_t)a1, &p);
    uint64_t result = fx_z63_og_stock_plan(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!selects || !og_fix_enter()) return result;
    uint32_t path = og_plan_path(spec, &p);
    if (fx_z63_record_h265_active()) {
        if (path == FX_Z63_NRAW_OPENGATE_6K && result == (uint64_t)OG_REC6)
            (void)fx_z63_opengate_fix_plan_record(OG_REC6, OG_BLOCK_STOCK,
                                                  OG_BLOCK_OPEN,
                                                  FX_Z63_NRAW_OPENGATE_6K);
        og_fix_leave();
        return result;
    }
    uint32_t kind = atomic_load_explicit(&state->opengate_latch, memory_order_acquire);
    uint32_t mode = atomic_load_explicit(&state->opengate_plan_mode, memory_order_acquire);
    if (og_ld32(OG_MOVIE_WORD) != p.movie_ready && !(mode && og_running_movie(&p))) {
        if (!path) {
            if (mode) og_latch(state, 0u, 0u);
            atomic_thread_fence(memory_order_seq_cst);
            (void)fx_z63_opengate_sync(0u);
        }
        og_fix_leave();
        return result;
    }
    if ((kind != FX_Z63_NRAW_OPENGATE_4K && kind != FX_Z63_NRAW_OPENGATE_6K) ||
        path != kind || !fx_z63_opengate_slots_allow(kind)) {
        og_fix_leave();
        return result;
    }
    (void)fx_z63_opengate_sync(kind);
    uintptr_t record = kind == FX_Z63_NRAW_OPENGATE_6K ? OG_REC6 : OG_REC4;
    if (result == (uint64_t)record)
        (void)fx_z63_opengate_fix_plan_record(record, OG_BLOCK_STOCK, OG_BLOCK_OPEN, kind);
    og_fix_leave();
    return result;
}

#if defined(__aarch64__)
#define OG_A3_RANGE(a) ((a) >= UINT64_C(0xa00000000) && (a) < UINT64_C(0xa40000000))
#else
#define OG_A3_RANGE(a) ((a) != 0u)
#endif

uint64_t fx_z63_opengate_nraw_header(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_og_stock_nraw_header(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t kind = fx_z63_opengate_plan_kind();
    if (kind && (uint32_t)a0 == 4u && OG_A3_RANGE(a3)) {
        uintptr_t out = (uintptr_t)a3;
        uintptr_t buffer = *(const volatile uint64_t *)(out + 0x18u);
        uint32_t bytes = *(const volatile uint32_t *)(out + 0x20u);
        if (buffer && bytes == OG_NRAW_BUFFER_SIZE)
            (void)fx_z63_opengate_fix_nraw_header(buffer, kind);
    }
    return result;
}

/* Sample-description writers 0x40CEFC9C (apch) and 0x40CEFEB8 (aprh): stock
 * copies the 86-byte template into the container's +0x248 buffer and writes
 * width = [obj+0x518], height = [obj+0x51c] into it as big-endian u16. Under
 * a latched ProRes plan the height is offered as the plan's full height for
 * the duration of the call, so the file describes the frame that is really
 * encoded, then the object field is put back for the rest of stock. The
 * width must still be the stock row's, else nothing is touched. */
static uint64_t og_prores_container(uint64_t (*stock)(uint64_t, uint64_t, uint64_t,
                                                       uint64_t, uint64_t, uint64_t,
                                                       uint64_t, uint64_t),
                                    uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t object = (uintptr_t)a0;
    uint32_t kind = fx_z63_opengate_plan_kind();
    uint32_t stock_h = 0u, open_h = 0u, stock_w = 0u;
    if (kind && object && fx_z63_opengate_slots_allow(kind)) {
        uint32_t file_type = fx_z63_opengate_latched_file_type();
        uint32_t width = og_ld32(object + 0x518u), height = og_ld32(object + 0x51cu);
        if (!fx_z63_opengate_prores_geometry(file_type, kind, &stock_w, &stock_h, &open_h) ||
            width != stock_w || height != stock_h)
            stock_h = 0u;
        if (stock_h) *(volatile uint32_t *)(uintptr_t)(object + 0x51cu) = open_h;
        if (stock_h)
            (void)atomic_fetch_add_explicit(
                &og_state()->prores_og_container_hits, 1u, memory_order_relaxed);
    }
    uint64_t result = stock(a0, a1, a2, a3, a4, a5, a6, a7);
    if (stock_h) *(volatile uint32_t *)(uintptr_t)(object + 0x51cu) = stock_h;
    return result;
}

extern uint64_t fx_z63_og_stock_prores_container(uint64_t, uint64_t, uint64_t, uint64_t,
                                                 uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_og_stock_prores_raw_container(uint64_t, uint64_t, uint64_t, uint64_t,
                                                     uint64_t, uint64_t, uint64_t, uint64_t);

uint64_t fx_z63_opengate_prores_container(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return og_prores_container(fx_z63_og_stock_prores_container, a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_opengate_prores_raw_container(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return og_prores_container(fx_z63_og_stock_prores_raw_container, a0, a1, a2, a3, a4, a5, a6,
                               a7);
}

/* Readers of the shared record (dims query 0x4105B32C at its five callers, the
 * sensor setup's second record copy 0x410AD7AC): another core's stock store
 * can land between that core's post-fix and this read, so their outputs are
 * fixed after they were written, under the same one-writer gate. */
uint64_t fx_z63_opengate_dims(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63OpenGatePolicy p;
    int have = port && og_policy_load(port, &p);
    uint32_t path = have ? og_plan_path((uintptr_t)a0, &p) : 0u;
    uint64_t result = fx_z63_og_stock_dims(a0, a1, a2, a3, a4, a5, a6, a7);
    uintptr_t out = (uintptr_t)a1;
    if (!have || path != FX_Z63_NRAW_OPENGATE_6K || !(uint32_t)result || !out ||
        !og_fix_enter())
        return result;
    int h265 = fx_z63_record_h265_active();
    if ((h265 || (fx_z63_opengate_plan_kind() == FX_Z63_NRAW_OPENGATE_6K &&
                  fx_z63_opengate_slots_allow(FX_Z63_NRAW_OPENGATE_6K))) &&
        og_ld16(out) == 6064u &&
        og_ld16(out + 2u) == 3432u)
        og_st16(out + 2u, 4040u);
    og_fix_leave();
    return result;
}

uint64_t fx_z63_opengate_sens(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_og_stock_memcpy(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if ((uintptr_t)a0 != OG_SENS_COPY2 || a2 != 0x78u || !port ||
        !og_policy_ready(port) || !og_fix_enter())
        return result;
    int h265 = fx_z63_record_h265_active();
    uint32_t kind = fx_z63_opengate_plan_kind();
    if (h265 && (uintptr_t)a1 == OG_REC6 + 0x19Cu) {
        if (og_ld16(OG_SENS_COPY1 + 6u) == 6064u &&
            og_row_mixed(OG_SENS_COPY1 + 2u) && og_row_mixed(OG_SENS_COPY2 + 2u) &&
            og_row_mixed(OG_SENS_COPY2 + 0x58u) &&
            og_block_known(OG_SENS_COPY2 + 0x66u, OG_BLOCK_STOCK, OG_BLOCK_OPEN)) {
            og_st16(OG_SENS_COPY1 + 2u, 4040u);
            og_st16(OG_SENS_COPY2 + 2u, 4040u);
            og_st16(OG_SENS_COPY2 + 0x58u, 4040u);
            og_put_block(OG_SENS_COPY2 + 0x66u, OG_BLOCK_OPEN);
        }
    } else if (kind && fx_z63_opengate_slots_allow(kind)) {
        if (kind == FX_Z63_NRAW_OPENGATE_6K && (uintptr_t)a1 == OG_REC6 + 0x19Cu) {
            if (og_ld16(OG_SENS_COPY1 + 6u) == 6064u &&
                og_row_mixed(OG_SENS_COPY1 + 2u) && og_row_mixed(OG_SENS_COPY2 + 2u) &&
                og_row_mixed(OG_SENS_COPY2 + 0x58u) &&
                og_block_known(OG_SENS_COPY2 + 0x66u, OG_BLOCK_STOCK, OG_BLOCK_OPEN)) {
                og_st16(OG_SENS_COPY1 + 2u, 4040u);
                og_st16(OG_SENS_COPY2 + 2u, 4040u);
                og_st16(OG_SENS_COPY2 + 0x58u, 4040u);
                og_put_block(OG_SENS_COPY2 + 0x66u, OG_BLOCK_OPEN);
            }
        } else if (kind == FX_Z63_NRAW_OPENGATE_4K &&
                   (uintptr_t)a1 == OG_REC4 + 0x19Cu &&
                   og_block_known(OG_SENS_COPY2 + 0x66u, OG_BLOCK_STOCK, OG_BLOCK_OPEN)) {
            og_put_block(OG_SENS_COPY2 + 0x66u, OG_BLOCK_OPEN);
        }
    }
    og_fix_leave();
    return result;
}

/* Leaf inputs: the record pointer must not alias the output. */
static int og_apart(uintptr_t in, uintptr_t out) {
    return in && out && (out + 4u <= in || out >= in + 0x30u);
}

static uint8_t og_in8(uintptr_t base) {
    return *(const volatile uint8_t *)og_addr(base);
}

/* The fixed 4K path of leaves 0x4105EB40 / EBC0 / EC38: byte 0, +0x14 == 1,
 * +0x24 in 3..4, +4 == 3, +0x20 == 4. */
static int og_leaf_base(uintptr_t in) {
    return !og_in8(in) && og_ld32(in + 0x14u) == 1u &&
           og_ld32(in + 0x24u) - 3u <= 1u && og_ld32(in + 4u) == 3u;
}

/* 0x4105EB40: 4K reduced rows 2288 -> 2692. */
uint64_t fx_z63_opengate_leaf_eb40(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint64_t result = fx_z63_og_stock_leaf_eb40(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !og_policy_ready(port) || !og_apart(in, out)) return result;
    if (fx_z63_record_h265_active() && !og_in8(in) &&
        og_ld32(in + 4u) == 3u &&
        !(og_leaf_base(in) && og_ld32(in + 0x20u) == 4u) &&
        og_ld16(out) == 6064u && og_ld16(out + 2u) == 3432u) {
        og_st16(out + 2u, 4040u);
        return result;
    }
    if (fx_z63_opengate_plan_kind() != FX_Z63_NRAW_OPENGATE_4K ||
        !og_leaf_base(in) || og_ld32(in + 0x20u) != 4u)
        return result;
    if (og_ld16(out) == 4040u && og_ld16(out + 2u) == 2288u) og_st16(out + 2u, 2692u);
    return result;
}

/* 0x4105EBC0: coded rows 2276 -> 2692 (4K) / 3410 -> 4040 (6K). */
uint64_t fx_z63_opengate_leaf_ebc0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint64_t result = fx_z63_og_stock_leaf_ebc0(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !og_policy_ready(port) || !og_apart(in, out)) return result;
    if (fx_z63_record_h265_active() && !og_in8(in) &&
        og_ld32(in + 4u) == 3u && og_ld16(out) == 6064u &&
        og_ld16(out + 2u) == 3432u) {
        og_st16(out + 2u, 4040u);
        return result;
    }
    uint32_t kind = fx_z63_opengate_plan_kind();
    if ((kind != FX_Z63_NRAW_OPENGATE_4K && kind != FX_Z63_NRAW_OPENGATE_6K) ||
        !og_leaf_base(in))
        return result;
    if (kind == FX_Z63_NRAW_OPENGATE_4K && og_ld32(in + 0x20u) == 4u &&
        og_ld16(out) == 4040u && og_ld16(out + 2u) == 2276u)
        og_st16(out + 2u, 2692u);
    else if (kind == FX_Z63_NRAW_OPENGATE_6K && og_ld32(in + 0x20u) != 4u &&
             og_ld16(out) == 6060u && og_ld16(out + 2u) == 3410u)
        og_st16(out + 2u, 4040u);
    return result;
}

/* 0x4105EC38: 4K active rows 2268 -> 2688. */
uint64_t fx_z63_opengate_leaf_ec38(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint64_t result = fx_z63_og_stock_leaf_ec38(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !og_policy_ready(port) || !og_apart(in, out) ||
        fx_z63_opengate_plan_kind() != FX_Z63_NRAW_OPENGATE_4K ||
        !og_leaf_base(in) || og_ld32(in + 0x20u) != 4u)
        return result;
    if (og_ld16(out + 2u) == 2268u &&
        og_ld16(out) == (og_ld32(in + 0x1Cu) == 1u ? 3466u : 4032u))
        og_st16(out + 2u, 2688u);
    return result;
}

/* 0x4105EE00, the size-class-7 path: 6K active rows 3402 -> 4032. */
static int og_ee00_path(uintptr_t in) {
    if (og_in8(in) || og_ld32(in + 0x14u) != 1u || og_ld32(in + 0x24u) - 3u <= 1u ||
        og_ld32(in + 0xCu) != 4u)
        return 0;
    uint32_t a = og_ld32(in + 0x2Cu), b = og_ld32(in + 0x20u), sel;
    if (a)
        sel = b == 2u ? 7u : b == 1u ? 2u : b;
    else
        sel = og_in8(in + 0x28u) ? 1u : b;
    return sel == 7u;
}

static int og_hv_ee00_path(uintptr_t in) {
    if (og_in8(in) || og_ld32(in + 0x14u) != 1u || og_ld32(in + 0x24u) - 3u <= 1u ||
        og_ld32(in + 0x0cu) != 4u || og_ld32(in + 0x1cu) == 1u)
        return 0;
    uint32_t a = og_ld32(in + 0x2cu), b = og_ld32(in + 0x20u), sel;
    if (a) sel = b == 2u ? 7u : b == 1u ? 2u : b;
    else sel = og_in8(in + 0x28u) ? 1u : b;
    return sel == 2u;
}

uint64_t fx_z63_opengate_leaf_ee00(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint64_t result = fx_z63_og_stock_leaf_ee00(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !og_policy_ready(port) || !og_apart(in, out)) return result;
    if (fx_z63_record_h265_active() && og_hv_ee00_path(in) &&
        og_ld16(out) == 5760u && og_ld16(out + 2u) == 3240u) {
        og_st16(out + 2u, 3840u);
        return result;
    }
    if (fx_z63_opengate_plan_kind() != FX_Z63_NRAW_OPENGATE_6K ||
        !og_ee00_path(in))
        return result;
    if (og_ld16(out) == 6048u && og_ld16(out + 2u) == 3402u) og_st16(out + 2u, 4032u);
    return result;
}

/* Classifier 0x41175E5C. The type-5 movie path returns in[4]+7 for in[4]
 * in 4..6 (sensor modes 11, 12, 13) and 10 for every other in[4]; all four
 * are stock 16:9 readout modes. With open gate latched the sensor mode is 8,
 * the one the full-height plan uses. Mapping only the fall-through 10 (the
 * z63patch rule, derived against an emulator fixture) left real-camera
 * movie readings whose in[4] is 4..6 on a 16:9 mode while the record and
 * display geometry were already at 4040 rows, which stretches the picture. */
static _Atomic uint32_t s_og_cls_in0, s_og_cls_in4, s_og_cls_stock, s_og_cls_out, s_og_cls_hits;

void fx_z63_opengate_classify_diag(uint32_t out[5]) {
    if (!out) return;
    out[0] = atomic_load_explicit(&s_og_cls_in0, memory_order_relaxed);
    out[1] = atomic_load_explicit(&s_og_cls_in4, memory_order_relaxed);
    out[2] = atomic_load_explicit(&s_og_cls_stock, memory_order_relaxed);
    out[3] = atomic_load_explicit(&s_og_cls_out, memory_order_relaxed);
    out[4] = atomic_load_explicit(&s_og_cls_hits, memory_order_relaxed);
}

uint64_t fx_z63_opengate_classify(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0;
    uint64_t result = fx_z63_og_stock_classify(a0, a1, a2, a3, a4, a5, a6, a7);
    uint64_t mapped = result;
    uint32_t in0 = in ? og_ld32(in) : 0u;
    uint32_t in4 = in ? og_ld32(in + 4u) : 0u;
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63OpenGatePolicy p;
    if (port && og_policy_load(port, &p)) {
        uint32_t kind = fx_z63_opengate_plan_kind();
        if (((kind == FX_Z63_NRAW_OPENGATE_4K || kind == FX_Z63_NRAW_OPENGATE_6K) ||
             fx_z63_record_h265_active()) &&
            in && in0 == p.classify_in0 &&
            (uint32_t)result >= p.classify_first &&
            (uint32_t)result <= p.classify_last) {
            mapped = p.classify_mode;
            atomic_fetch_add_explicit(&s_og_cls_hits, 1u, memory_order_relaxed);
        }
    }
    atomic_store_explicit(&s_og_cls_in0, in0, memory_order_relaxed);
    atomic_store_explicit(&s_og_cls_in4, in4, memory_order_relaxed);
    atomic_store_explicit(&s_og_cls_stock, (uint32_t)result, memory_order_relaxed);
    atomic_store_explicit(&s_og_cls_out, (uint32_t)mapped, memory_order_relaxed);
    return mapped;
}
