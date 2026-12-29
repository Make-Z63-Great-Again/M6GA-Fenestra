/* Z6III C2.01 privileged debug control probes: runtime preimage check,
 * EL1 registers, AT-probed DDR read, gate policy enforcement, remote key,
 * UI navigation/state, and fail-closed UI tap. */
#include "z63_debug_internal.h"
#include "fenestra_weak.h"
#include "z63_c201_addrs.h"

FX_WEAK_DECL(int, fx_z63_ui_tap_preimage_ok, (void));
FX_WEAK_DECL(int, fx_z63_ui_tap_inject, (uint32_t norm_x, uint32_t norm_y, uint32_t action));
#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
FX_WEAK_DECL(int, fx_z63_test_debug_preimage_ok, (void));
FX_WEAK_DECL(int, fx_z63_test_debug_key, (uint32_t key_id, uint32_t mask_word, uint32_t mask));
FX_WEAK_DECL(uint32_t, fx_z63_test_debug_nav, (uint32_t page_id));
#endif

int fx_z63_debug_ctrl_runtime_words_ok(void) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
#define CHECK_WORD(addr, word) \
    if (*(const volatile uint32_t *)(uintptr_t)(addr) != (uint32_t)(word)) return 0
    Z63_C201_DEBUG_RUNTIME_CHECKS(CHECK_WORD);
#undef CHECK_WORD
    return 1;
#else
    return FX_WEAK_HOOK_PRESENT(fx_z63_test_debug_preimage_ok)
        ? fx_z63_test_debug_preimage_ok() : 1;
#endif
}

static uint32_t sys_status(FxPortState *s, FxZ63DebugControlState *d,
                           uint8_t *out, uint32_t cap, uint32_t *ob) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    FxPtp *ptp = fx_port_core_ptp(s);
    if (!fs || cap < sizeof(FxZ63DebugPortFacts)) return FX_Z63_DEBUG_ARGUMENT;
    FxZ63DebugPortFacts f;
    memset(&f, 0, sizeof(f));
    f.protocol = FX_Z63_DEBUG_PROTOCOL_VERSION;
    f.master_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
    f.dev_mode = atomic_load_explicit(&fs->gate.dev_mode, memory_order_acquire) != 0u;
    f.ptp_enabled = ptp ? (atomic_load_explicit(&ptp->enabled, memory_order_acquire) != 0u) : 0u;
    f.attached = atomic_load_explicit(&d->owner_attached, memory_order_acquire) != 0u;
    f.preimage_ok = d->preimage_ok;
    f.menu_attached = atomic_load_explicit(&s->menu_attached, memory_order_acquire) != 0u;
    f.module_count = atomic_load_explicit(&s->modules, memory_order_acquire);
    f.card_mounted = fx_z63_dbg_card_mounted() ? 1u : 0u;
    f.power_ok = fx_z63_dbg_power_ok() ? 1u : 0u;
    f.active_drive = (uint32_t)(uint8_t)fx_port_active_drive();
    f.negotiated_chunk = d->negotiated_chunk;
    f.bulk_payload_cap = d->bulk_payload_cap;
    memcpy(out, &f, sizeof(f));
    *ob = (uint32_t)sizeof(f);
    return FX_Z63_DEBUG_OK;
}

static uint32_t sys_registers(uint8_t *out, uint32_t cap, uint32_t *ob) {
    if (cap < 80u) return FX_Z63_DEBUG_ARGUMENT;
    uint64_t v[10];
    memset(v, 0, sizeof(v));
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(v[0]));
    __asm__ volatile("mrs %0, DAIF" : "=r"(v[1]));
    __asm__ volatile("mrs %0, TTBR0_EL1" : "=r"(v[2]));
    __asm__ volatile("mrs %0, TTBR1_EL1" : "=r"(v[3]));
    __asm__ volatile("mrs %0, TCR_EL1" : "=r"(v[4]));
    __asm__ volatile("mrs %0, MAIR_EL1" : "=r"(v[5]));
    __asm__ volatile("mrs %0, VBAR_EL1" : "=r"(v[6]));
    __asm__ volatile("mrs %0, TPIDRRO_EL0" : "=r"(v[7]));
    __asm__ volatile("mrs %0, CNTPCT_EL0" : "=r"(v[8]));
    __asm__ volatile("mrs %0, CNTFRQ_EL0" : "=r"(v[9]));
#endif
    for (uint32_t i = 0u; i < 10u; ++i) dbg_put64(out + i * 8u, v[i]);
    *ob = 80u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t sys_read_memory(const FxZ63DebugControlCall *c,
                                uint8_t *out, uint32_t cap, uint32_t *ob) {
    uint64_t addr = c->address;
    uint32_t len = c->arg0;
    if (!len || len > FX_Z63_DEBUG_MEMORY_CHUNK || len > cap) return FX_Z63_DEBUG_ARGUMENT;
    if (addr < FX_Z63_DEBUG_RAM_BEGIN || addr >= FX_Z63_DEBUG_RAM_END ||
        len > FX_Z63_DEBUG_RAM_END - addr)
        return FX_Z63_DEBUG_DENIED;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    for (uint64_t pg = addr & ~(uint64_t)0xfffu; pg <= ((addr + len - 1u) & ~(uint64_t)0xfffu); pg += 0x1000u) {
        uint64_t par = 1u;
        __asm__ volatile("at s1e1r, %0\nisb\nmrs %1, par_el1" : "=r"(par) : "r"(pg) : "memory");
        if (par & 1u) return FX_Z63_DEBUG_DENIED;
    }
    const volatile uint8_t *src = (const volatile uint8_t *)(uintptr_t)addr;
    for (uint32_t i = 0u; i < len; ++i) out[i] = src[i];
    *ob = len;
    return FX_Z63_DEBUG_OK;
#else
    (void)out; (void)ob;
    return FX_Z63_DEBUG_UNSUPPORTED;
#endif
}

static uint32_t sys_gate_get_set(FxPortState *s, const FxZ63DebugControlCall *c,
                                 uint8_t *out, uint32_t cap, uint32_t *ob) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || cap < 24u) return FX_Z63_DEBUG_ARGUMENT;
    uint32_t fid = c->arg0;
    int on = (c->arg1 & FX_Z63_DEBUG_GATE_FLAG_ENABLE) != 0u;
    uint32_t bit = 0u;
    int in_k_catalog = fid != FX_Z63_DEBUG_GATE_MASTER && fx_z63_gate_code_bit(fid, &bit);
    if (c->command == FX_Z63_DBG_IO_GATE_SET) {
        /* Security gate: remote writes never touch developer mode (24) or
         * card_write (31), and never change format protection (32). */
        if (fid == Z63_FEATURE_DEBUG_BRIDGE || fid == Z63_FEATURE_CARD_WRITE ||
            fid == Z63_FEATURE_SAFE_FORMAT)
            return FX_Z63_DEBUG_DENIED;
        if (fid != FX_Z63_DEBUG_GATE_MASTER) {
            if (!in_k_catalog || fid > Z63_FEATURE_CATALOG_COUNT)
                return FX_Z63_DEBUG_DENIED;
        }
        int rc = (fid == FX_Z63_DEBUG_GATE_MASTER)
            ? fx_z63_gate_set_master(s, on)
            : fx_z63_gate_set_feature(s, fid, on);
        if (rc != Z63_GATE_OK)
            return rc == Z63_GATE_ERR_GATED ? FX_Z63_DEBUG_DENIED : FX_Z63_DEBUG_ARGUMENT;
        if (c->arg1 & FX_Z63_DEBUG_GATE_FLAG_PERSIST) {
            /* Background dirty tick may hold saving=1; wait up to 2s for it to
             * release so our freshly set mask is the one saved to GATE.CFG. */
            uint64_t deadline = 0u;
            int saved = Z63_GATE_ERR_STORE;
            for (uint32_t spin = 0u; spin < 2000u; ++spin) {
                saved = fx_z63_gate_save_to_card(s);
                if (saved == Z63_GATE_OK) break;
                if (atomic_load_explicit(&fs->gate.saving, memory_order_acquire) == 0u) {
                    if (deadline) break;
                }
#if defined(__aarch64__) && defined(FX_FREESTANDING)
                if (!deadline) deadline = (uint64_t)fx_z63_dbg_now_ms() + 2000u;
                if (fx_z63_dbg_now_ms() > (uint32_t)deadline) break;
                (void)FX_PORT_FN(FX_PORT_TASK_DELAY, int32_t (*)(uint32_t))(1u);
#else
                if (++spin > 64u) break;
#endif
            }
            if (saved != Z63_GATE_OK) return FX_Z63_DEBUG_NOT_READY;
            if (atomic_load_explicit(&fs->gate.save_error, memory_order_acquire) != 0u ||
                fs->gate.on_card_bytes == 0u)
                return FX_Z63_DEBUG_NOT_READY;
        }
    }
    uint32_t master_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
    uint32_t armed = 0u, visible = 0u, persisted = 0u;
    uint64_t disk_mask = 0u;
    int disk_master = 0;
    int disk_ok = fs->gate.on_card_bytes >= Z63_GATE_RECORD_BYTES &&
        fx_z63_gate_record_decode(fs->gate.on_card, fs->gate.on_card_bytes, &disk_master, &disk_mask) == Z63_GATE_OK;
    if (fid == FX_Z63_DEBUG_GATE_MASTER) {
        armed = (uint32_t)(fs->gate.enabled_mask & 0xffffffffu);
        visible = master_on;
        persisted = fs->gate.on_card_bytes != 0u;
    } else if (in_k_catalog) {
        uint64_t bmask = UINT64_C(1) << bit;
        uint64_t target = (fs->gate.catalog_mask & bmask) ? fs->gate.next_mask : fs->gate.enabled_mask;
        int developer = fx_z63_gate_volatile_dev(fid);
        armed = developer ? (uint32_t)fx_z63_gate_get_feature(fs, fid) : ((target & bmask) != 0u);
        visible = 1u;
        persisted = developer ? (atomic_load(&fs->gate.dev_disk) == Z63_DEV_ON)
                              : (disk_ok && (disk_mask & bmask));
    } else {
        return FX_Z63_DEBUG_ARGUMENT;
    }
    dbg_put32(out + 0, fid); dbg_put32(out + 4, master_on); dbg_put32(out + 8, armed);
    dbg_put32(out + 12, visible); dbg_put32(out + 16, persisted); dbg_put32(out + 20, 0u);
    *ob = 24u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t sys_remote_key(FxZ63DebugControlState *d, const FxZ63DebugControlCall *c,
                               uint8_t *out, uint32_t cap, uint32_t *ob) {
    /* Verified C2.01 input-state masks (table 0x42b8f35c / 0x42b8f424):
     * word0 carries directional pad bits (+8 in input state), word1 carries
     * SW1 OK/MENU and stock back-to-parent keycode 0x16 (+0x1c). */
    static const uint32_t k_w0[8] = {0u, 0x20u, 0x10u, 0x40u, 0x80u, 0u, 0u, 0u};
    static const uint32_t k_w1[8] = {0u, 0u, 0u, 0u, 0u, 1u, 0x8000u, 0x80u};
    if (c->arg0 < 1u || c->arg0 > 7u) return FX_Z63_DEBUG_ARGUMENT;
    if (!d->preimage_ok || !fx_z63_debug_ctrl_runtime_words_ok()) {
        d->preimage_ok = 0u;
        return FX_Z63_DEBUG_INTEGRITY;
    }
    uint32_t mask_w0 = k_w0[c->arg0], mask_w1 = k_w1[c->arg0];
    uint32_t reply_mask = mask_w0 | mask_w1;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    uint32_t press[4] = {mask_w0, mask_w1, 0u, 0u};
    uint32_t release[4] = {0u, 0u, 0u, 0u};
    uint64_t enq = ((uint64_t (*)(uint32_t *, uint32_t *, void *, void *, uint32_t))
        (uintptr_t)Z63_C201_DEBUG_KEY_ENQUEUE_FN)(press, release, 0, 0, 0u);
    if (!(enq & 1u)) return FX_Z63_DEBUG_NOT_READY;
    uintptr_t grp = ((uintptr_t (*)(void))(uintptr_t)Z63_C201_DEBUG_EVENT_GROUP_FN)();
    if (grp < FX_Z63_DEBUG_RAM_BEGIN || grp >= FX_Z63_DEBUG_RAM_END)
        return FX_Z63_DEBUG_INTEGRITY;
    /* Signal input-ready bit 1 (0x2) only, exactly like stock IRQ 0x40413794;
     * never touch menu-close bits 0x1/0x11 or high window bits. */
    ((void (*)(uintptr_t, uint32_t))(uintptr_t)Z63_C201_DEBUG_EVENT_SET_FN)(grp, 2u);
#else
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_test_debug_key) ||
        !fx_z63_test_debug_key(c->arg0, mask_w1, reply_mask))
        return FX_Z63_DEBUG_NOT_READY;
#endif
    if (cap >= 16u) {
        dbg_put32(out, c->arg0); dbg_put32(out + 4, reply_mask);
        dbg_put32(out + 8, 1u); dbg_put32(out + 12, 0u);
        *ob = 16u;
    }
    return FX_Z63_DEBUG_OK;
}

static uint32_t sys_ui_goto(FxZ63DebugControlState *d, const FxZ63DebugControlCall *c,
                            uint8_t *out, uint32_t cap, uint32_t *ob) {
    uint32_t pg = c->arg0;
    if (pg != 690u && (pg < 0x7000u || pg > 0x7019u)) return FX_Z63_DEBUG_DENIED;
    if (!d->preimage_ok || !fx_z63_debug_ctrl_runtime_words_ok()) {
        d->preimage_ok = 0u;
        return FX_Z63_DEBUG_INTEGRITY;
    }
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    (void)fx_port_menu_navigate(pg);
#else
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_test_debug_nav) || !fx_z63_test_debug_nav(pg))
        return FX_Z63_DEBUG_NOT_READY;
#endif
    if (cap >= 12u) { dbg_put32(out, pg); dbg_put32(out + 4, 1u); dbg_put32(out + 8, d->preimage_ok); *ob = 12u; }
    return FX_Z63_DEBUG_OK;
}

static uint32_t sys_ui_state(FxPortState *s, FxZ63DebugControlState *d,
                             uint8_t *out, uint32_t cap, uint32_t *ob) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || cap < 40u) return FX_Z63_DEBUG_ARGUMENT;
    const FxPortHal *hal = fx_port_hal();
    const FxNativePage *cur = (hal && hal->ui.current_page) ? (const FxNativePage *)hal->ui.current_page() : 0;
    uint32_t flags = (atomic_load_explicit(&s->menu_attached, memory_order_acquire) ? FX_Z63_DEBUG_UI_FLAG_MENU_INSTALLED : 0u) |
                     ((FX_WEAK_HOOK_PRESENT(fx_z63_ui_tap_preimage_ok) && fx_z63_ui_tap_preimage_ok()) ? FX_Z63_DEBUG_UI_FLAG_TAP_CONFIRMED : 0u) |
                     (d->preimage_ok ? (FX_Z63_DEBUG_UI_FLAG_GOTO_CONFIRMED | FX_Z63_DEBUG_UI_FLAG_KEY_CONFIRMED) : 0u);
    dbg_put32(out + 0, cur ? (cur->identity >> 16) : 0u);
    dbg_put32(out + 4, cur ? fx_native_page_row_index(cur) : 0u);
    dbg_put32(out + 8, s->setup.count);
    dbg_put32(out + 12, atomic_load_explicit(&fs->gate.master_on, memory_order_acquire));
    dbg_put32(out + 16, (uint32_t)(fs->gate.enabled_mask & 0xffffffffu));
    dbg_put32(out + 20, flags);
    dbg_put32(out + 24, d->preimage_ok);
    dbg_put32(out + 28, (uint32_t)(fs->gate.enabled_mask >> 32));
    dbg_put64(out + 32, (uint64_t)(uintptr_t)cur);
    *ob = 40u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t sys_ui_tap(const FxZ63DebugControlCall *c,
                           uint8_t *out, uint32_t cap, uint32_t *ob) {
    /* Wire contract: arg0 = norm_x, arg1 = norm_y, address = action (0..2). */
    uint32_t action = (uint32_t)c->address;
    if (c->arg0 > FX_Z63_DEBUG_UI_NORM_MAX || c->arg1 > FX_Z63_DEBUG_UI_NORM_MAX ||
        action > 2u || c->bytes) return FX_Z63_DEBUG_ARGUMENT;
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_ui_tap_preimage_ok) || !fx_z63_ui_tap_preimage_ok())
        return FX_Z63_DEBUG_UNSUPPORTED;
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_ui_tap_inject) || !fx_z63_ui_tap_inject(c->arg0, c->arg1, action))
        return FX_Z63_DEBUG_INTEGRITY;
    if (cap >= 20u) {
        dbg_put32(out, c->arg0); dbg_put32(out + 4, c->arg1); dbg_put32(out + 8, action);
        dbg_put32(out + 12, 1u); dbg_put32(out + 16, 1u); *ob = 20u;
    }
    return FX_Z63_DEBUG_OK;
}

static int dev_control_allowed(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    return fs && atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u &&
           atomic_load_explicit(&fs->gate.dev_mode, memory_order_acquire) != 0u;
}

static uint32_t sys_screen_capture(FxPortState *s, FxZ63DebugControlState *d,
                                   const FxZ63DebugControlCall *c, uint8_t *out,
                                   uint32_t cap, uint32_t *ob) {
    if (c->arg0 || c->arg1 || c->bytes || c->address || cap < 24u)
        return FX_Z63_DEBUG_ARGUMENT;
    fx_z63_dbg_release_screen(d);
    if (!dev_control_allowed(s) || !fx_z63_dbg_io_active(s)) return FX_Z63_DEBUG_DENIED;
    if (!d->preimage_ok || !fx_z63_debug_ctrl_runtime_words_ok())
        return FX_Z63_DEBUG_INTEGRITY;
    if (!dbg_bulk_data_ptr(d) || !d->bulk_req) return FX_Z63_DEBUG_NOT_READY;
    uint32_t before[10], after[10], n = 0u;
    /* Allow any installed native/extension menu plane, including stock pages
     * reached via remote keys; identity 0 means no live menu page. */
    if (sys_ui_state(s, d, (uint8_t *)before, sizeof(before), &n) != FX_Z63_DEBUG_OK ||
        !before[0] || !(before[5] & FX_Z63_DEBUG_UI_FLAG_MENU_INSTALLED))
        return FX_Z63_DEBUG_NOT_READY;

    uint32_t status = fx_z63_dbg_screen_budget(DBG_SCREEN_BYTES);
    if (status != FX_Z63_DEBUG_OK) return status;
    uint8_t *pixels = fx_port_allocate(DBG_SCREEN_BYTES);
    if (!pixels) return FX_Z63_DEBUG_NO_SPACE;
    status = fx_z63_dbg_screen_budget(0u);
    if (status == FX_Z63_DEBUG_OK) status = fx_z63_dbg_screen_pixels(pixels);
    if (status == FX_Z63_DEBUG_OK) status = fx_z63_dbg_screen_budget(0u);
    if (status == FX_Z63_DEBUG_OK &&
        (sys_ui_state(s, d, (uint8_t *)after, sizeof(after), &n) != FX_Z63_DEBUG_OK ||
         memcmp(before, after, sizeof(before)) != 0))
        status = FX_Z63_DEBUG_BUSY;
    if (status != FX_Z63_DEBUG_OK || !dev_control_allowed(s) || !fx_z63_dbg_io_active(s)) {
        fx_port_release(pixels);
        return status == FX_Z63_DEBUG_OK ? FX_Z63_DEBUG_DENIED : status;
    }
    if (++d->screen_token == 0u) ++d->screen_token;
    d->screen_pixels = pixels;
    d->bulk_last_active_ms = fx_z63_dbg_now_ms();
    dbg_put32(out + 0u, d->screen_token);
    dbg_put32(out + 4u, DBG_SCREEN_WIDTH);
    dbg_put32(out + 8u, DBG_SCREEN_HEIGHT);
    dbg_put32(out + 12u, DBG_SCREEN_BYTES);
    dbg_put32(out + 16u, before[0]);
    dbg_put32(out + 20u, before[1]);
    *ob = 24u;
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_dbg_screen_read(FxPortState *s, FxZ63DebugControlState *d,
                                const FxZ63DebugBulkFd *b, uint32_t *ptp_rc) {
    FxPtp *ptp = fx_port_core_ptp(s);
    uint8_t *data = dbg_bulk_data_ptr(d);
    if (!dev_control_allowed(s) || !fx_z63_dbg_io_active(s)) return FX_Z63_DEBUG_DENIED;
    if (!ptp || !data || b->handle != d->screen_token) return FX_Z63_DEBUG_STALE;
    uint32_t status = fx_z63_dbg_screen_idle();
    if (status != FX_Z63_DEBUG_OK) {
        fx_z63_dbg_release_screen(d);
        return status;
    }
    if (!d->screen_pixels) return FX_Z63_DEBUG_STALE;
    if (b->status != FX_Z63_DEBUG_SCREENSHOT || b->flags || b->total_hint ||
        !b->length || b->length > d->negotiated_chunk || b->offset >= DBG_SCREEN_BYTES ||
        b->length > DBG_SCREEN_BYTES - b->offset)
        return FX_Z63_DEBUG_ARGUMENT;
    memcpy(data, d->screen_pixels + b->offset, b->length);
    d->bulk_last_active_ms = fx_z63_dbg_now_ms();
    return fx_z63_dbg_commit_read(s, ptp, b, data, b->length, DBG_SCREEN_BYTES,
                                  FX_Z63_DEBUG_OK, ptp_rc);
}

uint32_t fx_z63_dbg_exec_sys_io(FxPortState *s, FxZ63DebugControlState *d,
                                const FxZ63DebugControlCall *c, uint8_t *out, uint32_t cap,
                                uint32_t *out_bytes) {
    *out_bytes = 0u;
    switch (c->command) {
    case FX_Z63_DBG_IO_TIME_MS:
        if (cap < 4u) return FX_Z63_DEBUG_ARGUMENT;
        dbg_put32(out, fx_z63_dbg_now_ms());
        *out_bytes = 4u;
        return FX_Z63_DEBUG_OK;
    case FX_Z63_DBG_IO_STATUS: return sys_status(s, d, out, cap, out_bytes);
    case FX_Z63_DBG_IO_REGISTERS:
        return dev_control_allowed(s) ? sys_registers(out, cap, out_bytes) : FX_Z63_DEBUG_DENIED;
    case FX_Z63_DBG_IO_READ_MEMORY:
        return dev_control_allowed(s) ? sys_read_memory(c, out, cap, out_bytes) : FX_Z63_DEBUG_DENIED;
    case FX_Z63_DBG_IO_MENU:
        if (cap < 32u) return FX_Z63_DEBUG_ARGUMENT;
        dbg_put32(out + 0, atomic_load_explicit(&s->menu_attached, memory_order_acquire) != 0u);
        dbg_put32(out + 4, s->setup.count);
        dbg_put32(out + 8, atomic_load_explicit(&s->phase, memory_order_acquire));
        dbg_put32(out + 12, 0u);
        dbg_put64(out + 16, (uint64_t)FX_PORT_SETUP_ID);
        dbg_put64(out + 24, (uint64_t)(uintptr_t)&s->setup);
        *out_bytes = 32u;
        return FX_Z63_DEBUG_OK;
    case FX_Z63_DBG_IO_MODULES:
        if (cap < 8u) return FX_Z63_DEBUG_ARGUMENT;
        dbg_put32(out + 0, atomic_load_explicit(&s->modules, memory_order_acquire));
        dbg_put32(out + 4, 0u);
        *out_bytes = 8u;
        return FX_Z63_DEBUG_OK;
    case FX_Z63_DBG_IO_GATE_GET: return sys_gate_get_set(s, c, out, cap, out_bytes);
    case FX_Z63_DBG_IO_GATE_SET:
        return dev_control_allowed(s) ? sys_gate_get_set(s, c, out, cap, out_bytes) : FX_Z63_DEBUG_DENIED;
    case FX_Z63_DBG_IO_REMOTE_KEY:
        return dev_control_allowed(s) ? sys_remote_key(d, c, out, cap, out_bytes) : FX_Z63_DEBUG_DENIED;
    case FX_Z63_DBG_IO_UI_GOTO:
        return dev_control_allowed(s) ? sys_ui_goto(d, c, out, cap, out_bytes) : FX_Z63_DEBUG_DENIED;
    case FX_Z63_DBG_IO_UI_STATE: return sys_ui_state(s, d, out, cap, out_bytes);
    case FX_Z63_DBG_IO_UI_TAP:
        return dev_control_allowed(s) ? sys_ui_tap(c, out, cap, out_bytes) : FX_Z63_DEBUG_DENIED;
    case FX_Z63_DBG_IO_SCREEN_CAPTURE:
        return sys_screen_capture(s, d, c, out, cap, out_bytes);
    default: return FX_Z63_DEBUG_UNSUPPORTED;
    }
}
