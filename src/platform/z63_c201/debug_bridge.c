/* C2.01 controlled debug bridge. Flash/NVM/firmware writes stay outside this interface. */
#include "debug_bridge.h"
#include "fenestra_debug_control.h"
#include "port.h"
#include "ptp.h"
#include "module_worker.h"
#include "storage_paths.h"
#include "fenestra_gate.h"
#include "z63_feature_catalog.h"
#include "../../card_boot_native.h"
#include "card_boot_profile.h"
#include "fenestra_memory.h"
#include "fenestra_ptp.h"
#include "fenestra_services.h"
#include "fenestra_sha256.h"
#include "save_diag.h"
#include "z63_debug_card_fs.h"
#include "raw_precapture.h"
#include "z63_assets.h"
#include "h265_log3g10.h"
#include "item51_runtime.h"
#include "log_interlock.h"
#include "view_assist_runtime.h"
#if defined(__aarch64__)
#include "z63_debug_profile.h"
#endif

extern int fx_card_port_card_mounted(void);
extern uint64_t fx_z63_menu_navigate(uint32_t page);
extern const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void) __attribute__((weak));
extern const FxZ63SaveDiag *fx_z63_lut3d_save_diag(void) __attribute__((weak));
extern const FxZ63SaveDiag *fx_z63_fn3_save_diag(void) __attribute__((weak));
extern void fx_z63_dehaze_diag(int *preimage, int *provider, int *error,
                               uint32_t *strength, const char **route)
    __attribute__((weak));
/* Unconfirmed C2.01 ABIs stay fail-closed behind weak/preimage-gated hooks. */
extern uint32_t fx_z63_card_seek64(int32_t, int64_t, uint32_t, uint64_t *) __attribute__((weak));
extern uint32_t fx_z63_card_mkdir(const char *) __attribute__((weak));
extern uint32_t fx_z63_directory_open(const char *, int32_t *) __attribute__((weak));
extern uint32_t fx_z63_directory_next(int32_t, void *) __attribute__((weak));
extern uint32_t fx_z63_directory_close(int32_t) __attribute__((weak));
extern int fx_z63_card_write_power_ok(void) __attribute__((weak));
extern int fx_z63_ui_tap_preimage_ok(void) __attribute__((weak));
extern int fx_z63_ui_tap_inject(uint32_t norm_x, uint32_t norm_y, uint32_t action) __attribute__((weak));

#define DEBUG_DIAG_PATH FX_Z63_CONFIG_DIR "\\DIAG.TXT"
#define DEBUG_DIAG_TEMP_PATH FX_Z63_CONFIG_DIR "\\DIAG.NEW"
#define DEBUG_FLAG_PATH FX_Z63_CONFIG_DIR "\\B_" FX_BOOT_FIRMWARE_TAG ".FLG"
#define DEBUG_FLAG_BAK_PATH FX_Z63_CONFIG_DIR "\\B_" FX_BOOT_FIRMWARE_TAG ".BAK"
#define DEBUG_CARD_PREFIX FX_Z63_CONFIG_DIR "\\"
#define DEBUG_FS_OPEN_WRITE 0x301u
#define DEBUG_FS_OPEN_CREATE 0x302u
#define DEBUG_DIAG_OPEN_CREATE 0x302u


enum { FX_Z63_LOG_INFO = 1u, FX_Z63_LOG_WARNING = 2u, FX_Z63_LOG_ERROR = 3u };
/* On-demand bulk transfer buffers: 0 bytes allocated when Developer Mode is
 * off, when idle, or when talking to a legacy host. Released immediately on
 * disable/detach/disconnect/shutdown or after idle timeout. */
#define FX_Z63_DEBUG_EXT_IDLE_MS 10000u
#define FX_Z63_DEBUG_BUSY_POLL_MS 5000u
#define FX_Z63_DEBUG_EXT_HEADROOM 128u
static struct {
    uint8_t *req;
    uint8_t *resp;
    uint8_t *comp;
    uint8_t *scratch;
    uint32_t payload_bytes;   /* multiple of 64, passed to fx_ptp_attach_buffers */
    uint32_t max_chunk;       /* negotiated FS chunk (512 when inactive) */
    uint32_t attached;        /* 1 while mounted on state->ptp */
    uint32_t pending_attach;
    uint32_t pending_detach;
    _Atomic uint32_t last_activity_ms;
    _Atomic uint32_t activity_seen;
    _Atomic uint32_t busy_active;
} debug_ext;
extern int fx_card_port_boot_aborted(void);
extern uint32_t fx_z63_color_read_setting(uint32_t, uint32_t *);
extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);

static uint32_t now_ms(void) {
    return (uint32_t)fx_card_boot_clock_ms(0);
}

void fx_z63_debug_note_activity(void) {
    atomic_store_explicit(&debug_ext.last_activity_ms, now_ms(), memory_order_release);
    atomic_store_explicit(&debug_ext.activity_seen, 1u, memory_order_release);
}

int fx_z63_debug_busy_poll(void) {
    if (!atomic_load_explicit(&debug_ext.busy_active, memory_order_acquire))
        return 0;
    if (!atomic_load_explicit(&debug_ext.activity_seen, memory_order_acquire))
        return 0;
    const uint32_t last = atomic_load_explicit(&debug_ext.last_activity_ms, memory_order_acquire);
    return (uint32_t)(now_ms() - last) < FX_Z63_DEBUG_BUSY_POLL_MS;
}

uint32_t fx_z63_debug_negotiated_chunk(void) {
    return debug_ext.max_chunk >= FX_Z63_DEBUG_FS_CHUNK
               ? debug_ext.max_chunk
               : FX_Z63_DEBUG_FS_CHUNK;
}

uint8_t *fx_z63_debug_io_scratch(uint32_t *cap_out) {
    if (cap_out) *cap_out = 0u;
    if (!debug_ext.scratch || !debug_ext.payload_bytes) return 0;
    if (cap_out) *cap_out = debug_ext.payload_bytes;
    return debug_ext.scratch;
}

static void ext_free_storage(void) {
    if (debug_ext.req) { fx_card_boot_release(0, debug_ext.req); debug_ext.req = 0; }
    if (debug_ext.resp) { fx_card_boot_release(0, debug_ext.resp); debug_ext.resp = 0; }
    if (debug_ext.comp) { fx_card_boot_release(0, debug_ext.comp); debug_ext.comp = 0; }
    if (debug_ext.scratch) { fx_card_boot_release(0, debug_ext.scratch); debug_ext.scratch = 0; }
    debug_ext.payload_bytes = 0u;
    debug_ext.max_chunk = FX_Z63_DEBUG_FS_CHUNK;
    debug_ext.attached = 0u;
    debug_ext.pending_attach = 0u;
    debug_ext.pending_detach = 0u;
}

void fx_z63_debug_ext_release(FxZ63PortState *state) {
    debug_ext.max_chunk = FX_Z63_DEBUG_FS_CHUNK;
    debug_ext.pending_attach = 0u;
    if (!debug_ext.req && !debug_ext.resp && !debug_ext.comp && !debug_ext.scratch) {
        debug_ext.pending_detach = 0u;
        debug_ext.attached = 0u;
        debug_ext.payload_bytes = 0u;
        return;
    }
    if (debug_ext.attached && state) {
        uint8_t *rq = 0, *rs = 0, *cp = 0;
        const uint32_t rc = fx_ptp_detach_buffers(&state->ptp, &rq, &rs, &cp);
        if (rc == FX_PTP_BUSY) {
            debug_ext.pending_detach = 1u;
            return;
        }
        debug_ext.attached = 0u;
    }
    ext_free_storage();
}

void fx_z63_debug_ext_poll(FxZ63PortState *state) {
    if (!state) return;
    atomic_store_explicit(&debug_ext.busy_active,
                          (state->debug.attached && state->debug.enabled) ? 1u : 0u,
                          memory_order_release);
    if (debug_ext.pending_detach) {
        uint8_t *rq = 0, *rs = 0, *cp = 0;
        if (fx_ptp_detach_buffers(&state->ptp, &rq, &rs, &cp) == FX_PTP_OK) {
            debug_ext.attached = 0u;
            ext_free_storage();
        }
        return;
    }
    if (debug_ext.pending_attach && debug_ext.req && debug_ext.resp &&
        debug_ext.comp && debug_ext.payload_bytes) {
        if (fx_ptp_attach_buffers(&state->ptp, debug_ext.req, debug_ext.resp,
                                  debug_ext.comp, debug_ext.payload_bytes) == FX_PTP_OK) {
            debug_ext.attached = 1u;
            debug_ext.pending_attach = 0u;
        }
        return;
    }
    if (debug_ext.attached &&
        (!state->debug.attached || !state->debug.enabled ||
         (atomic_load_explicit(&debug_ext.activity_seen, memory_order_acquire) &&
          (uint32_t)(now_ms() - atomic_load_explicit(&debug_ext.last_activity_ms,
                                                     memory_order_acquire)) >
              FX_Z63_DEBUG_EXT_IDLE_MS))) {
        fx_z63_debug_ext_release(state);
    }
}

uint32_t fx_z63_debug_fs_caps_negotiate(FxZ63PortState *state, uint32_t host_max,
                                        FxZ63DebugFsCaps *out) {
    if (!state || !out) return FX_Z63_DEBUG_ARGUMENT;
    memset(out, 0, sizeof(*out));
    const uint32_t base_flags = FX_Z63_DEBUG_FS_CAPS_FLAG_UNBOUNDED_READ;
    if (host_max <= FX_Z63_DEBUG_FS_CHUNK || !state->debug.enabled ||
        !state->debug.preimage_ok) {
        fx_z63_debug_ext_release(state);
        out->max_chunk = FX_Z63_DEBUG_FS_CHUNK;
        out->ptp_payload_limit = FX_PTP_PAYLOAD;
        out->flags = base_flags;
        return FX_Z63_DEBUG_OK;
    }
    uint32_t want = host_max;
    if (want > FX_Z63_DEBUG_FS_BULK_CHUNK_MAX) want = FX_Z63_DEBUG_FS_BULK_CHUNK_MAX;
    if (want > FX_Z63_DEBUG_FS_CHUNK) {
        /* If already allocated at >= want, reuse without reallocating. */
        if (debug_ext.req && debug_ext.resp && debug_ext.comp &&
            debug_ext.scratch && debug_ext.payload_bytes >= want + FX_Z63_DEBUG_EXT_HEADROOM) {
            debug_ext.max_chunk = want;
            fx_z63_debug_note_activity();
            out->max_chunk = want;
            out->ptp_payload_limit = debug_ext.payload_bytes;
            out->flags = base_flags |
                         FX_Z63_DEBUG_FS_CAPS_FLAG_READ_BULK |
                         FX_Z63_DEBUG_FS_CAPS_FLAG_WRITE_BULK |
                         FX_Z63_DEBUG_FS_CAPS_FLAG_DIAG_AUDIT_BULK;
            return FX_Z63_DEBUG_OK;
        }
        /* Try descending chunk sizes on demand so a tight heap falls back cleanly. */
        static const uint32_t tiers[] = { 32768u, 16384u, 8192u, 4096u };
        uint32_t chosen = 0u;
        uint32_t pl = 0u;
        uint8_t *rq = 0, *rs = 0, *cp = 0, *sc = 0;
        for (uint32_t i = 0u; i < sizeof(tiers) / sizeof(tiers[0]); ++i) {
            if (tiers[i] > want) continue;
            uint32_t need_pl = (tiers[i] + FX_Z63_DEBUG_EXT_HEADROOM + 63u) & ~63u;
            uint32_t frame_bytes = FX_PTP_HEADER + need_pl;
            rq = fx_card_boot_allocate(0, frame_bytes);
            rs = rq ? fx_card_boot_allocate(0, frame_bytes) : 0;
            cp = rs ? fx_card_boot_allocate(0, frame_bytes) : 0;
            sc = cp ? fx_card_boot_allocate(0, need_pl) : 0;
            if (rq && rs && cp && sc) {
                chosen = tiers[i];
                pl = need_pl;
                break;
            }
            if (rq) { fx_card_boot_release(0, rq); rq = 0; }
            if (rs) { fx_card_boot_release(0, rs); rs = 0; }
            if (cp) { fx_card_boot_release(0, cp); cp = 0; }
            if (sc) { fx_card_boot_release(0, sc); sc = 0; }
        }
        if (chosen) {
            fx_z63_debug_ext_release(state);
            debug_ext.req = rq;
            debug_ext.resp = rs;
            debug_ext.comp = cp;
            debug_ext.scratch = sc;
            debug_ext.payload_bytes = pl;
            debug_ext.max_chunk = chosen;
            debug_ext.pending_attach = 1u;
            debug_ext.pending_detach = 0u;
            fx_z63_debug_note_activity();
            out->max_chunk = chosen;
            out->ptp_payload_limit = pl;
            out->flags = base_flags |
                         FX_Z63_DEBUG_FS_CAPS_FLAG_READ_BULK |
                         FX_Z63_DEBUG_FS_CAPS_FLAG_WRITE_BULK |
                         FX_Z63_DEBUG_FS_CAPS_FLAG_DIAG_AUDIT_BULK;
            return FX_Z63_DEBUG_OK;
        }
    }
    fx_z63_debug_ext_release(state);
    out->max_chunk = FX_Z63_DEBUG_FS_CHUNK;
    out->ptp_payload_limit = FX_PTP_PAYLOAD;
    out->flags = base_flags;
    return FX_Z63_DEBUG_OK;
}


/* Never spin forever: the USB/session task also takes this lock while the
 * worker may be servicing a slow card job. Callers fail closed with BUSY.
 * The wait yields so the holder (same priority) can finish its card job
 * instead of being starved by a busy loop. ~1 s total. */
enum { FX_Z63_DEBUG_LOCK_WAITS = 200u };
static int lock(FxZ63PortState *state) {
    for (uint32_t i = 0u; i < FX_Z63_DEBUG_LOCK_WAITS; ++i) {
        if (!atomic_exchange_explicit(&state->debug_lock, 1u, memory_order_acquire)) return 1;
        if (fx_card_boot_wait_ms(0, 5u) != FX_OK) return 0;
    }
    return !atomic_exchange_explicit(&state->debug_lock, 1u, memory_order_acquire);
}

static void unlock(FxZ63PortState *state) {
    atomic_store_explicit(&state->debug_lock, 0u, memory_order_release);
}

static int binding_match(const FxZ63PortState *state, FxPlatformOwner *owner, uint64_t token) {
    return token && owner && state->debug_token == token &&
           state->debug_owner == (uintptr_t)owner;
}

static int master_allowed(const FxZ63PortState *state) {
    if (!state) return 0;
    if (!atomic_load_explicit(&state->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    if (atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire) == 0u)
        return 0;
    return state->fenestra_allowed_fn &&
        state->fenestra_allowed_fn(&state->fenestra_adapter, "debug_bridge");
}

int fx_z63_debug_runtime_words_ok(void) {
#if defined(__aarch64__)
#define CHECK_WORD(address, word) \
    if (*(const volatile uint32_t *)(uintptr_t)(address) != (uint32_t)(word)) return 0
    FX_Z63_DEBUG_RUNTIME_CHECKS(CHECK_WORD);
#undef CHECK_WORD
#endif
    return 1;
}

static void resume_workers(FxZ63PortState *state) {
    if (!state || !state->workers) return;
    const uint32_t count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    for (uint32_t i = 0u; i < count; ++i)
        (void)fx_z63_worker_set_runtime_enabled(state->workers[i], 1u);
}

void fx_z63_debug_disable_locked(FxZ63PortState *state, const char *reason) {
    fx_ptp_enable(&state->ptp, 0);
    fx_z63_debug_ext_release(state);
    atomic_store_explicit(&debug_ext.busy_active, 0u, memory_order_release);
    state->debug.enabled = 0u;
    state->debug.write_enabled = 0u;
    state->debug.trigger_pending = 0u;
    state->debug.trigger_action = 0u;
    fx_z63_debug_fs_abort(state);
    resume_workers(state);
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(), reason);
}

/* Shared by BIND_ENABLE and the menu arm path; caller holds debug_lock. */
static int enable_locked(FxZ63PortState *state) {
    if (!state->debug.enabled) {
        fx_ptp_enable(&state->ptp, 1);
        state->debug.enabled =
            atomic_load_explicit(&state->ptp.enabled, memory_order_acquire) ? 1u : 0u;
        state->debug.trigger_pending = 0u;
        state->debug.trigger_action = 0u;
        if (state->debug.enabled)
            fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                             "USB debug enabled; Flash/NVM writes prohibited");
    }
    return state->debug.enabled != 0u;
}

static FxResult copy_status(FxZ63PortState *state, FxServiceReply *reply) {
    if (!reply) return FX_ARGUMENT;
    FxZ63DebugBindingStatus status;
    fx_z63_debug_binding_status(&state->debug, &status);
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

void fx_z63_debug_prepare(FxZ63PortState *state) {
    if (!state) return;
    fx_z63_debug_init(&state->debug);
    atomic_store_explicit(&state->debug_lock, 0u, memory_order_relaxed);
    state->debug_owner = 0u;
    state->debug_token = 0u;
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                     "bridge initialized; disabled; Flash/NVM writes prohibited");
}

void fx_z63_debug_set_preimage(FxZ63PortState *state, int ready) {
    if (!state) return;
    if (!lock(state)) return;
    state->debug.preimage_ok = ready && fx_z63_debug_runtime_words_ok() ? 1u : 0u;
    if (!state->debug.preimage_ok) {
        state->debug.write_enabled = 0u;
        fx_z63_debug_fs_abort(state);
        fx_z63_debug_log(&state->debug, FX_Z63_LOG_ERROR, now_ms(),
                         "stock preimage mismatch; bridge disabled");
    }
    unlock(state);
}

void fx_z63_debug_session_changed(FxZ63PortState *state) {
    if (!state) return;
    if (!lock(state)) return;
    fx_z63_debug_ext_release(state);
    state->debug.trigger_pending = 0u;
    state->debug.trigger_action = 0u;
    fx_z63_debug_fs_abort(state);
    if (!state->debug.enabled || !state->debug.preimage_ok) {
        state->debug.write_enabled = 0u;
    } else if (atomic_load_explicit(&state->fenestra_gate_enforced,
                                    memory_order_acquire)) {
        /* USB reconnect keeps the menu's explicit write consent; an old
         * session never revokes a menu switch. Aborted partial uploads are
         * restarted from scratch by the next FS_WRITE_BEGIN. */
        state->debug.write_enabled =
            fx_z63_fenestra_gate_feature_enabled(state, Z63_FEATURE_CARD_WRITE)
                ? 1u : 0u;
    }
    resume_workers(state);
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                     "PTP session changed; pending job dropped");
    unlock(state);
}

void fx_z63_debug_revoke(FxZ63PortState *state) {
    if (!state) return;
    if (!lock(state)) return;
    fx_z63_debug_disable_locked(state, "Fenestra master switch OFF; debug bridge disabled");
    unlock(state);
}

/* C2.01 renders no module UI, so the menu's "debug bridge" feature arm is the
 * explicit ENABLE. The gate arms features only while its master is on; the
 * master mirror is still stale on the first boot pass, so require the probed
 * preimage state here instead of fx_z63_ptp_ready(). */
int fx_z63_debug_arm(FxZ63PortState *state) {
    if (!state || fx_card_port_boot_aborted()) return 0;
    if (!lock(state)) return 0;
    const int ready = atomic_load_explicit(&state->ptp_ready, memory_order_acquire) != 0u &&
                      state->debug.preimage_ok && fx_z63_debug_runtime_words_ok();
    int ok = 0;
    if (ready) {
        ok = enable_locked(state);
    } else {
        fx_z63_debug_log(&state->debug, FX_Z63_LOG_WARNING, now_ms(),
                         "USB debug arm refused: PTP not ready");
    }
    unlock(state);
    return ok;
}

/* Card write permission is armed only by the Fenestra menu feature, never by
 * a host request. It is revoked with the debug bridge and defaults OFF. */
int fx_z63_debug_write_arm(FxZ63PortState *state, int enable) {
    if (!state) return 0;
    if (!lock(state)) return 0;
    int ok = 0;
    const uint32_t was = state->debug.write_enabled;
    if (enable) {
        ok = state->debug.enabled && state->debug.preimage_ok &&
             fx_z63_debug_runtime_words_ok();
        state->debug.write_enabled = ok ? 1u : 0u;
    } else {
        state->debug.write_enabled = 0u;
        fx_z63_debug_fs_abort(state);
        ok = 1;
    }
    if (enable ? (!ok || was != state->debug.write_enabled) : was != 0u)
        fx_z63_debug_log(&state->debug, ok ? FX_Z63_LOG_INFO : FX_Z63_LOG_WARNING,
                         now_ms(), enable
                             ? (ok ? "card write permission enabled by menu"
                                   : "card write permission refused")
                             : "card write permission disabled");
    unlock(state);
    return ok;
}

/* Plan A: debug frames stay QUEUED until the camera.debug.control WLM takes
 * them with PTP_NEXT. With no owner attached (plugin off, not yet started or
 * faulted) nothing would ever answer and every later submit is BUSY: the USB
 * side sees a dead endpoint. The settings worker closes that gap by polling
 * once per tick; the backend answers debug frames with UNSUPPORTED without
 * touching the card or debug_lock. Runs off the USB task. */
void fx_z63_debug_orphan_poll(FxZ63PortState *state) {
    if (!state) return;
    /* Finish deferred abort cleanup (TMP removal and cached handle close) off
     * the debug_lock path, even while the plugin stays attached. */
    fx_z63_debug_fs_drain(state);
    fx_z63_debug_ext_poll(state);
    if (state->debug.attached ||
        !atomic_load_explicit(&state->ptp.enabled, memory_order_acquire))
        return;
    fx_z63_ptp_poll();
}

void fx_z63_debug_shutdown(FxZ63PortState *state) {
    if (!state) return;
    /* Shutdown must never wait on a bridge that is stuck inside the card
     * driver: a hung SD transaction would otherwise freeze the camera at
     * power-off until the battery is pulled. Revoke without the lock if so. */
    const int held = lock(state);
    fx_ptp_enable(&state->ptp, 0);
    fx_z63_debug_ext_release(state);
    atomic_store_explicit(&debug_ext.busy_active, 0u, memory_order_release);
    state->debug.enabled = 0u;
    state->debug.write_enabled = 0u;
    state->debug.attached = 0u;
    state->debug.trigger_pending = 0u;
    state->debug.trigger_action = 0u;
    state->debug_owner = 0u;
    state->debug_token = 0u;
    /* Without the lock the card and the fs state belong to the stuck holder:
     * leave both alone rather than touch the media that is hanging. */
    if (held) {
        fx_z63_debug_fs_abort(state);
        resume_workers(state);
        fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                         "shutdown revoked debug bridge and resumed workers");
        unlock(state);
        /* Cleanup runs without debug_lock and never waits on the card. */
        fx_z63_debug_fs_drain(state);
    }
}
FxResult fx_z63_debug_resource(FxZ63PortState *state, uint32_t operation,
                               FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                               const FxServiceRequest *request, FxServiceReply *reply) {
    if (!state || !owner || !cookie || !request || !reply) return FX_ARGUMENT;
    /* BIND_POLL drains one queued PTP job inline. The job's card probes take
     * the state lock themselves, so the lock must not be held across the poll
     * or the only debug worker self-deadlocks on the first FS_LIST job. */
    if (operation == FX_RESOURCE_CALL &&
        request->arg[2] == (uint64_t)FX_Z63_DEBUG_BIND_POLL) {
        if (request->bytes || request->arg[3]) return FX_ARGUMENT;
        if (!lock(state)) return FX_BUSY;
        if (!state->debug.attached || !binding_match(state, owner, token)) {
            unlock(state);
            return FX_STALE;
        }
        if (!master_allowed(state)) {
            fx_z63_debug_disable_locked(state, "Fenestra master switch OFF; poll denied");
            unlock(state);
            return FX_CAPABILITY;
        }
        const int enabled = state->debug.enabled != 0u;
        unlock(state);
        if (enabled) fx_z63_ptp_poll();
        if (!lock(state)) return FX_BUSY;
        FxResult polled = FX_OK;
        if (!state->debug.attached || !binding_match(state, owner, token))
            polled = FX_STALE;
        else
            polled = copy_status(state, reply);
        unlock(state);
        return polled;
    }
    if (!lock(state)) return FX_BUSY;
    FxResult result = FX_OK;
    if (operation == FX_RESOURCE_ATTACH) {
        if (!token) result = FX_ARGUMENT;
        else if (state->debug.attached) {
            if (binding_match(state, owner, token)) *cookie = token;
            else result = FX_BUSY;
        }
        else if (!master_allowed(state)) result = FX_CAPABILITY;
        else if (!fx_z63_ptp_ready()) result = FX_INTEGRITY;
        else if (!fx_z63_port_admits_modules()) result = FX_INTERRUPTED;
        else {
            const int enforced = atomic_load_explicit(
                &state->fenestra_gate_enforced, memory_order_acquire) != 0u;
            const int debug_feature = fx_z63_fenestra_gate_feature_enabled(
                state, Z63_FEATURE_DEBUG_BRIDGE) != 0;
            const int write_feature = fx_z63_fenestra_gate_feature_enabled(
                state, Z63_FEATURE_CARD_WRITE) != 0;
            const int bridge_ready = master_allowed(state) &&
                fx_z63_debug_runtime_words_ok() && fx_z63_ptp_ready() &&
                state->debug.preimage_ok;
            /* With the gate booted, its menu entries are the operator's
             * explicit consent; re-attaching must not discard them. Before
             * the gate boots, only an already-enabled bridge may be kept. */
            const int gate_consent = enforced ? debug_feature
                                              : state->debug.enabled != 0u;
            const int want_enabled = bridge_ready && gate_consent;
            state->debug_owner = (uintptr_t)owner;
            state->debug_token = token;
            state->debug.attached = 1u;
            state->debug.trigger_pending = 0u;
            state->debug.trigger_action = 0u;
            const int keep_enabled = want_enabled &&
                (state->debug.enabled != 0u || enable_locked(state));
            const int keep_write =
                keep_enabled && (enforced ? write_feature
                                          : state->debug.write_enabled != 0u);
            if (keep_enabled) {
                /* C2.01 has no module UI: the merged Developer Mode menu switch
                 * arms both debug bridge (24) and card write (31); keep
                 * write_enabled gated on bit 31 for internal consistency. */
                state->debug.enabled = 1u;
                state->debug.write_enabled = keep_write ? 1u : 0u;
                fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                 keep_write
                                     ? "module binding attached; gate-armed debug and card write kept"
                                     : "module binding attached; gate-armed debug bridge kept");
            } else {
                state->debug.write_enabled = 0u;
                fx_z63_debug_disable_locked(state, "module binding attached; debug bridge disabled");
            }
            *cookie = token;
        }
    } else if (operation == FX_RESOURCE_DETACH || operation == FX_RESOURCE_PANIC) {
        if (!binding_match(state, owner, token)) {
            result = state->debug.attached ? FX_STALE : FX_OK;
        } else {
            fx_ptp_enable(&state->ptp, 0);
            state->debug.enabled = 0u;
            state->debug.write_enabled = 0u;
            state->debug.attached = 0u;
            state->debug.trigger_pending = 0u;
            state->debug.trigger_action = 0u;
            state->debug_owner = 0u;
            state->debug_token = 0u;
            fx_z63_debug_fs_abort(state);
            resume_workers(state);
            if (operation == FX_RESOURCE_DETACH) *cookie = 0u;
            fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                             operation == FX_RESOURCE_PANIC
                                 ? "module panic revoked debug bridge"
                                 : "module binding detached; bridge disabled");
        }
    } else if (operation != FX_RESOURCE_CALL) {
        result = FX_CAPABILITY;
    } else if (!state->debug.attached || !binding_match(state, owner, token)) {
        result = FX_STALE;
    } else {
        const uint32_t command = (uint32_t)request->arg[2];
        if (command == FX_Z63_DEBUG_BIND_STATUS) {
            result = copy_status(state, reply);
        } else if (command == FX_Z63_DEBUG_BIND_ENABLE) {
            if (request->bytes || request->arg[3]) result = FX_ARGUMENT;
            else if (!master_allowed(state)) result = FX_CAPABILITY;
            else if (!fx_z63_ptp_ready() || fx_card_port_boot_aborted())
                result = FX_INTEGRITY;
            else
                result = enable_locked(state) ? copy_status(state, reply) : FX_STATE;
        } else if (command == FX_Z63_DEBUG_BIND_DISABLE) {
            if (request->bytes || request->arg[3]) result = FX_ARGUMENT;
            else {
                fx_ptp_enable(&state->ptp, 0);
                state->debug.enabled = 0u;
                state->debug.write_enabled = 0u;
                state->debug.trigger_pending = 0u;
                state->debug.trigger_action = 0u;
                fx_z63_debug_fs_abort(state);
                resume_workers(state);
                result = copy_status(state, reply);
                fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                 "USB debug disabled; session closed");
            }
        } else if (command == FX_Z63_DEBUG_BIND_POLL) {
            if (request->bytes || request->arg[3]) result = FX_ARGUMENT;
            else if (!master_allowed(state)) {
                fx_z63_debug_disable_locked(state, "Fenestra master switch OFF; poll denied");
                result = FX_CAPABILITY;
            } else {
                /* Plan A: PTP_NEXT/COMMIT in the control binding owns queued jobs. */
                result = copy_status(state, reply);
            }
        } else if (command == FX_Z63_DEBUG_BIND_ACK_TRIGGER) {
            if (request->bytes != sizeof(FxZ63DebugTriggerAck) || request->arg[3])
                result = FX_ARGUMENT;
            else {
                FxZ63DebugTriggerAck ack;
                memcpy(&ack, request->data, sizeof(ack));
                const uint32_t status = fx_z63_debug_ack_trigger(
                    &state->debug, ack.sequence, ack.result);
                result = status == FX_Z63_DEBUG_OK ? FX_OK :
                         status == FX_Z63_DEBUG_ARGUMENT ? FX_ARGUMENT :
                         status == FX_Z63_DEBUG_STALE ? FX_STALE : FX_STATE;
                if (result == FX_OK) {
                    result = copy_status(state, reply);
                    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                     ack.result ? "host trigger failed" : "host trigger complete");
                }
            }
        } else {
            result = FX_CAPABILITY;
        }
    }
    unlock(state);
    return result;
}

/* Plan A control binding: only a loaded WLM owner may attach. It receives a
 * typed primitive call surface and drives the async PTP_NEXT/COMMIT handoff. */
/* Long card reads (listing, chunks, DIAG, audit, flag) run without debug_lock:
 * the USB/session task, shutdown and revoke all need that lock and must never
 * wait behind a slow card job. The decision (attached, enabled) is made under
 * the lock and re-checked after the card call; the card access itself is
 * serialized by debug_card_lock inside the primitives. Upload steps also run
 * without debug_lock now; their fs_write bookkeeping and card handle are
 * serialized by debug_card_lock together with abort cleanup. */
static int command_touches_card(uint32_t command) {
    switch (command) {
    case FX_Z63_DEBUG_CONTROL_FS_STAT:
    case FX_Z63_DEBUG_CONTROL_FS_READ_CHUNK:
    case FX_Z63_DEBUG_CONTROL_FS_WRITE_BEGIN:
    case FX_Z63_DEBUG_CONTROL_FS_WRITE_CHUNK:
    case FX_Z63_DEBUG_CONTROL_FS_WRITE_COMMIT:
    case FX_Z63_DEBUG_CONTROL_FS_WRITE_ABORT:
    case FX_Z63_DEBUG_CONTROL_FS_LIST:
    case FX_Z63_DEBUG_CONTROL_FS_DELETE:
    case FX_Z63_DEBUG_CONTROL_FS_BACKUPS:
    case FX_Z63_DEBUG_CONTROL_FS_ROLLBACK:
    case FX_Z63_DEBUG_CONTROL_FS_AUDIT:
    case FX_Z63_DEBUG_CONTROL_DIAG_DUMP:
    case FX_Z63_DEBUG_CONTROL_DIAG_READ:
    case FX_Z63_DEBUG_CONTROL_FLAG_CLEAR:
    case FX_Z63_DEBUG_CONTROL_GATE_SET:
        return 1;
    default:
        return 0;
    }
}

/* Caller holds debug_lock. */
static uint32_t typed_call(FxZ63PortState *state, const FxZ63DebugControlCall *call,
                           FxServiceReply *reply) {
    uint32_t produced = 0u;
    uint8_t buffer[sizeof(reply->data)];
    const int card = command_touches_card(call->command);
    const uint32_t epoch = card ? fx_z63_debug_fs_epoch() : 0u;
    if (card) unlock(state);
    uint32_t status = fx_z63_debug_control_call(
        state, call, call->payload, call->bytes,
        buffer, (uint32_t)sizeof(buffer), &produced);
    if (card) {
        if (!lock(state)) return FX_Z63_DEBUG_BUSY;
        /* Revoked or disabled while the card was busy: drop the answer. */
        if (!state->debug.attached || !state->debug.enabled) {
            fx_z63_debug_fs_abort(state);
            return FX_Z63_DEBUG_DENIED;
        }
        /* Session revoke/abort raced this card call: its answer is stale. */
        if (status == FX_Z63_DEBUG_OK &&
            fx_z63_debug_fs_epoch() != epoch)
            status = FX_Z63_DEBUG_STALE;
    }
    if (status == FX_Z63_DEBUG_OK && produced <= sizeof(buffer))
        memcpy(reply->data, buffer, produced);
    reply->bytes = status == FX_Z63_DEBUG_OK ? produced : 0u;
    return status;
}

static int wlm_owner(const FxPlatformOwner *owner) {
    return owner && owner->module_image && owner->module_bytes >= 64u &&
           owner->module_segment_count && owner->module_entry_abi == FX_ABI;
}

FxResult fx_z63_debug_control_resource(FxZ63PortState *state, uint32_t operation,
                                       FxPlatformOwner *owner, uint64_t token,
                                       uint64_t *cookie, const FxServiceRequest *request,
                                       FxServiceReply *reply) {
    const int closing = operation == FX_RESOURCE_DETACH || operation == FX_RESOURCE_PANIC;
    if (!state || !owner || !cookie || (!closing && (!request || !reply))) return FX_ARGUMENT;
    if (closing) {
        if (atomic_exchange_explicit(&state->debug_lock, 1u, memory_order_acquire)) return FX_BUSY;
    } else {
        lock(state);
    }
    FxResult result = FX_OK;
    if (operation == FX_RESOURCE_ATTACH) {
        if (!token) result = FX_ARGUMENT;
        else if (!wlm_owner(owner)) result = FX_CAPABILITY;
        else if (state->debug.attached) {
            if (binding_match(state, owner, token)) *cookie = token;
            else result = FX_BUSY;
        } else if (!master_allowed(state)) result = FX_CAPABILITY;
        else if (!fx_z63_ptp_ready() || !fx_z63_debug_runtime_words_ok())
            result = FX_INTEGRITY;
        else if (!fx_z63_port_admits_modules()) result = FX_INTERRUPTED;
        else {
            const int enforced = atomic_load_explicit(&state->fenestra_gate_enforced,
                                                      memory_order_acquire) != 0u;
            const int debug_feature = fx_z63_fenestra_gate_feature_enabled(
                state, Z63_FEATURE_DEBUG_BRIDGE) != 0;
            const int write_feature = fx_z63_fenestra_gate_feature_enabled(
                state, Z63_FEATURE_CARD_WRITE) != 0;
            const int gate_consent = enforced ? debug_feature
                                              : state->debug.enabled != 0u;
            state->debug_owner = (uintptr_t)owner;
            state->debug_token = token;
            state->debug.attached = 1u;
            state->debug.trigger_pending = 0u;
            state->debug.trigger_action = 0u;
            const int keep_enabled = gate_consent &&
                (state->debug.enabled != 0u || enable_locked(state));
            const int keep_write = keep_enabled &&
                                   (enforced ? write_feature : state->debug.write_enabled != 0u);
            if (keep_enabled) {
                state->debug.enabled = 1u;
                state->debug.write_enabled = keep_write ? 1u : 0u;
                atomic_store_explicit(&debug_ext.busy_active, 1u, memory_order_release);
                fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                 "Plan A WLM attached; gate-armed debug bridge kept");
            } else {
                state->debug.write_enabled = 0u;
                fx_z63_debug_disable_locked(state,
                    "Plan A WLM attached; debug bridge disabled");
            }
            *cookie = token;
        }
    } else if (closing) {
        if (!binding_match(state, owner, token)) {
            result = state->debug.attached ? FX_STALE : FX_OK;
        } else {
            fx_ptp_enable(&state->ptp, 0);
            fx_z63_debug_ext_release(state);
            atomic_store_explicit(&debug_ext.busy_active, 0u, memory_order_release);
            state->debug.enabled = 0u;
            state->debug.write_enabled = 0u;
            state->debug.attached = 0u;
            state->debug.trigger_pending = 0u;
            state->debug.trigger_action = 0u;
            state->debug_owner = 0u;
            state->debug_token = 0u;
            fx_z63_debug_fs_abort(state);
            resume_workers(state);
            if (operation == FX_RESOURCE_DETACH) *cookie = 0u;
            fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                             operation == FX_RESOURCE_PANIC
                                 ? "Plan A WLM panic revoked debug bridge"
                                 : "Plan A WLM detached; bridge disabled");
        }
    } else if (operation != FX_RESOURCE_CALL) {
        result = FX_CAPABILITY;
    } else if (!state->debug.attached || !binding_match(state, owner, token)) {
        result = FX_STALE;
    } else if (!master_allowed(state)) {
        fx_z63_debug_disable_locked(state, "Fenestra master switch OFF; control denied");
        result = FX_CAPABILITY;
    } else if (!fx_z63_debug_runtime_words_ok() || !fx_z63_ptp_ready() ||
               fx_card_port_boot_aborted()) {
        fx_ptp_enable(&state->ptp, 0);
        state->debug.enabled = 0u;
        state->debug.write_enabled = 0u;
        state->debug.preimage_ok = 0u;
        result = FX_INTEGRITY;
    } else if (request->bytes > FX_SERVICE_BYTES || request->arg[3]) {
        result = FX_ARGUMENT;
    } else {
        const uint32_t command = (uint32_t)request->arg[2];
        if (command == FX_Z63_DEBUG_CONTROL_PTP_NEXT) {
            if (request->bytes) result = FX_ARGUMENT;
            else {
                fx_z63_debug_ext_poll(state);
                FxZ63DebugControlPtpRequest out;
                memset(&out, 0, sizeof(out));
                uint32_t copied = 0u, total = 0u;
                const uint32_t rc = fx_ptp_peek_request_head(
                    &state->ptp, &out.generation, &out.session, &out.request_id,
                    out.frame, sizeof(out.frame), &copied, &total);
                out.result = rc;
                if (rc == FX_PTP_OK) {
                    fx_z63_debug_note_activity();
                    int is_bulk = total > sizeof(out.frame);
                    if (!is_bulk && copied >= FX_Z63_DEBUG_HEADER) {
                        const uint32_t fop = (uint32_t)out.frame[6] | ((uint32_t)out.frame[7] << 8);
                        const uint32_t farg0 = (uint32_t)out.frame[12] |
                                               ((uint32_t)out.frame[13] << 8) |
                                               ((uint32_t)out.frame[14] << 16) |
                                               ((uint32_t)out.frame[15] << 24);
                        const uint32_t farg1 = (uint32_t)out.frame[24] |
                                               ((uint32_t)out.frame[25] << 8) |
                                               ((uint32_t)out.frame[26] << 16) |
                                               ((uint32_t)out.frame[27] << 24);
                        if ((fop == FX_Z63_DEBUG_FS_READ_CHUNK && farg0 > FX_Z63_DEBUG_FS_CHUNK) ||
                            (fop == FX_Z63_DEBUG_FS_AUDIT && farg1 > FX_Z63_DEBUG_FS_CHUNK) ||
                            (fop == FX_Z63_DEBUG_DIAG_READ && farg1 > FX_Z63_DEBUG_FS_CHUNK) ||
                            (fop == FX_Z63_DEBUG_FS_WRITE_CHUNK &&
                             total > FX_Z63_DEBUG_HEADER + FX_Z63_DEBUG_FS_CHUNK))
                            is_bulk = 1;
                    }
                    out.frame_bytes = is_bulk ? copied : total;
                    out.reserved = is_bulk ? FX_Z63_DEBUG_CONTROL_FLAG_BULK : 0u;
                }
                memcpy(reply->data, &out, sizeof(out));
                reply->bytes = (uint32_t)sizeof(out);
                reply->value[0] = rc;
            }
        } else if (command == FX_Z63_DEBUG_CONTROL_PTP_COMMIT) {
            if (request->bytes != sizeof(FxZ63DebugControlPtpCommit)) result = FX_ARGUMENT;
            else {
                FxZ63DebugControlPtpCommit commit;
                memcpy(&commit, request->data, sizeof(commit));
                if (commit.payload_bytes > FX_Z63_DEBUG_CONTROL_PAYLOAD_MAX)
                    result = FX_ARGUMENT;
                else {
                    const uint32_t rc = fx_ptp_commit_request(
                        &state->ptp, commit.generation, commit.session, commit.request_id,
                        commit.payload, commit.payload_bytes, commit.status);
                    reply->value[0] = rc;
                    fx_z63_debug_note_activity();
                    fx_z63_debug_ext_poll(state);
                }
            }
        } else if (command == FX_Z63_DEBUG_CONTROL_PTP_DROP) {
            if (request->bytes != sizeof(FxZ63DebugControlPtpDrop)) result = FX_ARGUMENT;
            else {
                FxZ63DebugControlPtpDrop drop;
                memcpy(&drop, request->data, sizeof(drop));
                reply->value[0] = fx_ptp_drop_request(
                    &state->ptp, drop.generation, drop.session, drop.request_id);
            }
        } else if (command == FX_Z63_DEBUG_CONTROL_CAPS) {
            if (request->bytes != sizeof(FxZ63DebugControlCall)) result = FX_ARGUMENT;
            else {
                FxZ63DebugControlCall call;
                memcpy(&call, request->data, sizeof(call));
                FxZ63DebugFsCaps caps;
                const uint32_t st = fx_z63_debug_fs_caps_negotiate(state, call.arg0, &caps);
                if (st == FX_Z63_DEBUG_OK) {
                    memcpy(reply->data, &caps, sizeof(caps));
                    reply->bytes = (uint32_t)sizeof(caps);
                }
                reply->value[0] = st;
            }
        } else if (command == FX_Z63_DEBUG_CONTROL_BULK_EXEC) {
            if (request->bytes != sizeof(FxZ63DebugControlBulkExec)) result = FX_ARGUMENT;
            else {
                FxZ63DebugControlBulkExec exec;
                memcpy(&exec, request->data, sizeof(exec));
                uint32_t ptp_rc = FX_PTP_OK;
                unlock(state);
                const uint32_t st = fx_z63_debug_control_bulk_exec(state, &exec, &ptp_rc);
                if (!lock(state)) return FX_BUSY;
                reply->value[0] = st;
                reply->value[1] = ptp_rc;
                fx_z63_debug_note_activity();
                fx_z63_debug_ext_poll(state);
            }
        } else {
            if (request->bytes != sizeof(FxZ63DebugControlCall)) result = FX_ARGUMENT;
            else {
                FxZ63DebugControlCall call;
                memcpy(&call, request->data, sizeof(call));
                if (call.bytes > sizeof(call.payload)) result = FX_ARGUMENT;
                else if (call.command == FX_Z63_DEBUG_CONTROL_ENABLE) {
                    if (call.bytes || call.arg0 || call.arg1 || call.address)
                        result = FX_ARGUMENT;
                    else if (!fx_z63_ptp_ready() || fx_card_port_boot_aborted())
                        result = FX_INTEGRITY;
                    else if (!enable_locked(state)) { result = FX_STATE; reply->value[0] = FX_Z63_DEBUG_NOT_READY; }
                    else {
                        atomic_store_explicit(&debug_ext.busy_active, 1u, memory_order_release);
                        result = copy_status(state, reply);
                        reply->value[0] = FX_Z63_DEBUG_OK;
                    }
                } else if (call.command == FX_Z63_DEBUG_CONTROL_DISABLE) {
                    if (call.bytes || call.arg0 || call.arg1 || call.address)
                        result = FX_ARGUMENT;
                    else {
                        fx_ptp_enable(&state->ptp, 0);
                        fx_z63_debug_ext_release(state);
                        atomic_store_explicit(&debug_ext.busy_active, 0u, memory_order_release);
                        state->debug.enabled = 0u;
                        state->debug.write_enabled = 0u;
                        state->debug.trigger_pending = 0u;
                        state->debug.trigger_action = 0u;
                        fx_z63_debug_fs_abort(state);
                        resume_workers(state);
                        result = copy_status(state, reply);
                        reply->value[0] = FX_Z63_DEBUG_OK;
                    }
                } else {
                    const uint32_t status = typed_call(state, &call, reply);
                    reply->value[0] = status;
                }
            }
        }
    }
    unlock(state);
    return result;
}
