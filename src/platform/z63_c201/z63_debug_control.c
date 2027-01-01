/* Z6III C2.01 thin camera.debug.control v2 (ABI 2) lifecycle, lock, bulk
 * buffer management, PTP op-10 async mailbox, and resource dispatcher.
 * Zero .data/.bss. Default OFF; Developer Mode is strictly session-only. */
#include "z63_debug_internal.h"
#include "fenestra_weak.h"

#ifdef FX_CARD_PORT_INPUTS
extern int fx_card_port_card_mounted(void);
#endif

FX_WEAK_DECL(int, fx_z63_card_write_power_ok, (void));
#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
FX_WEAK_DECL(uint32_t, fx_z63_test_debug_time_ms, (void));
#endif

uint32_t fx_z63_dbg_now_ms(void) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    uint64_t cnt = 0u, frq = 0u;
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(cnt));
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frq));
    return frq ? (uint32_t)((cnt * 1000u) / frq) : 0u;
#else
    return FX_WEAK_HOOK_PRESENT(fx_z63_test_debug_time_ms) ? fx_z63_test_debug_time_ms() : 0u;
#endif
}

static int dbg_lock(FxZ63DebugControlState *d) {
    uint32_t zero = 0u;
    return d && atomic_compare_exchange_strong_explicit(&d->lock, &zero, 1u,
        memory_order_acquire, memory_order_relaxed);
}

static void dbg_unlock(FxZ63DebugControlState *d) {
    if (d) atomic_store_explicit(&d->lock, 0u, memory_order_release);
}

static FxZ63DebugControlState *dbg_of(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    return fs ? fs->debug : 0;
}

int fx_z63_dbg_card_mounted(void) {
#ifdef FX_CARD_PORT_INPUTS
    return fx_card_port_card_mounted();
#else
    return 1;
#endif
}

int fx_z63_dbg_power_ok(void) {
    return !FX_WEAK_HOOK_PRESENT(fx_z63_card_write_power_ok) || fx_z63_card_write_power_ok();
}

static int master_active(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    return fs && atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
}

/* HELLO publishes generation:sequence. Disconnect advances generation but
 * leaves backend_session intact, including across endpoint re-enable. */
static uint64_t debug_session(FxPortState *s) {
    if (!s || !master_active(s) || !fx_port_menu_ptp_active()) return 0u;
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (fs->debug_slot && !(fs->gate.next_mask & (UINT64_C(1) << 41))) return 0u;
    FxPtp *p = fx_port_core_ptp(s);
    FxZ63DebugControlState *d = dbg_of(s);
    if (!p || !d || !atomic_load(&p->enabled)) return 0u;
    uint64_t id = atomic_load(&p->backend_session);
    uint32_t gen = atomic_load(&p->generation);
    if (!(uint32_t)id || gen == UINT32_MAX || (id >> 32) != gen ||
        id == atomic_load(&d->revoked_session)) return 0u;
    return id;
}

uint64_t fx_z63_debug_session(void) {
    return debug_session(fx_port_state());
}

int fx_z63_dbg_io_active(FxPortState *s) {
    uint64_t id = debug_session(s);
    return id && id == atomic_load(&dbg_of(s)->io_session);
}

uint32_t fx_z63_dbg_mutation_gate(FxPortState *s) {
    if (!fx_z63_dbg_io_active(s)) return FX_Z63_DEBUG_DENIED;
    if (!fx_z63_dbg_card_mounted()) return FX_Z63_DEBUG_NOT_READY;
    if (!fx_z63_dbg_power_ok()) return FX_Z63_DEBUG_LOW_POWER;
    return FX_Z63_DEBUG_OK;
}

void fx_z63_dbg_raw_close_one(FxZ63DebugControlState *d, uint32_t slot) {
    if (slot >= FX_Z63_DEBUG_FS_HANDLES || d->raw_fds[slot] < 0) return;
    int32_t fd = d->raw_fds[slot];
    d->raw_fds[slot] = -1;
    d->raw_modes[slot] = 0u;
    d->media_files[slot] = 0u;
    if (!fx_port_media_removed()) fx_z63_dbg_os_raw_close(fd);
}

void fx_z63_dbg_raw_close_all(FxZ63DebugControlState *d) {
    fx_z63_dbg_close_dir(d);
    for (uint32_t i = 0u; i < FX_Z63_DEBUG_FS_HANDLES; ++i)
        fx_z63_dbg_raw_close_one(d, i);
}

void fx_z63_dbg_release_bulk(FxPortState *s, FxZ63DebugControlState *d) {
    if (!d || atomic_load(&d->owner_users)) return;
    fx_z63_dbg_release_screen(d);
    FxPtp *ptp = s ? fx_port_core_ptp(s) : 0;
    if (ptp && (d->bulk_req || d->bulk_resp || d->bulk_comp)) {
        uint8_t *r0 = 0, *r1 = 0, *r2 = 0;
        if (fx_ptp_detach_buffers(ptp, &r0, &r1, &r2) != FX_PTP_OK) return;
    }
    if (d->bulk_req) { fx_port_release(d->bulk_req); d->bulk_req = 0; }
    if (d->bulk_resp) { fx_port_release(d->bulk_resp); d->bulk_resp = 0; }
    if (d->bulk_comp) { fx_port_release(d->bulk_comp); d->bulk_comp = 0; }
    if (d->io_scratch) { fx_port_release(d->io_scratch); d->io_scratch = 0; }
    d->bulk_payload_cap = 0u;
    d->screen_bulk = 0u;
    d->io_scratch_cap = 0u;
    d->negotiated_chunk = FX_Z63_DEBUG_FS_CHUNK;
}

int fx_z63_dbg_ensure_bulk(FxPortState *s, FxZ63DebugControlState *d, uint32_t want_chunk) {
    if (want_chunk < FX_Z63_DEBUG_FS_CHUNK) want_chunk = FX_Z63_DEBUG_FS_CHUNK;
    if (want_chunk > FX_Z63_DEBUG_FS_BULK_CHUNK_MAX) want_chunk = FX_Z63_DEBUG_FS_BULK_CHUNK_MAX;
    uint32_t frame_payload = (DBG_BULK_PAYLOAD_DEFAULT + 64u + 63u) & ~63u;
    uint32_t frame_bytes = FX_PTP_HEADER + frame_payload;
    int new_scratch = !d->io_scratch;
    if (new_scratch) {
        d->io_scratch = fx_port_allocate(DBG_BULK_SCRATCH_CAP);
        if (!d->io_scratch) return 0;
        d->io_scratch_cap = DBG_BULK_SCRATCH_CAP;
    }
    FxPtp *ptp = s ? fx_port_core_ptp(s) : 0;
    if (ptp && !d->bulk_req) {
        uint8_t *b0 = fx_port_allocate(frame_bytes);
        uint8_t *b1 = fx_port_allocate(frame_bytes);
        uint8_t *b2 = fx_port_allocate(frame_bytes);
        if (b0 && b1 && b2 && fx_ptp_attach_buffers(ptp, b0, b1, b2, frame_payload) == FX_PTP_OK) {
            d->bulk_req = b0; d->bulk_resp = b1; d->bulk_comp = b2;
            d->bulk_payload_cap = frame_payload;
        } else {
            if (b0) fx_port_release(b0);
            if (b1) fx_port_release(b1);
            if (b2) fx_port_release(b2);
            if (new_scratch) {
                fx_port_release(d->io_scratch);
                d->io_scratch = 0;
                d->io_scratch_cap = 0u;
            }
            return 0;
        }
    }
    d->negotiated_chunk = want_chunk;
    d->bulk_last_active_ms = fx_z63_dbg_now_ms();
    return 1;
}

static uint32_t (*find_card_seek64(void))(int32_t, int64_t, uint32_t, uint64_t *) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    const FxPlatform *p = fx_platform_target();
    if (!p || !p->bindings) return 0;
    static const char key[] = "camera.card.seek64";
    for (uint32_t i = 0u; i < p->count; ++i) {
        const FxNamedBinding *b = &p->bindings[i];
        if (!b->name || b->kind != FX_BIND_FUNCTION || b->abi != FX_CALL_U64_8 || !b->address)
            continue;
        uint32_t k = 0u;
        while (key[k] && b->name[k] == key[k]) ++k;
        if (!key[k] && !b->name[k])
            return (uint32_t (*)(int32_t, int64_t, uint32_t, uint64_t *))(uintptr_t)b->address;
    }
#endif
    return 0;
}

/* --- Lifecycle & FxPortFeatureHooks glue --- */
int fx_z63_debug_ctrl_init(FxZ63FeatureState *fs) {
    if (!fs) return 0;
    FxZ63DebugControlState *d = fx_port_allocate((uint32_t)sizeof(*d));
    if (!d) return 0;
    memset(d, 0, sizeof(*d));
    d->media_dir = -1;
    for (uint32_t i = 0u; i < FX_Z63_DEBUG_FS_HANDLES; ++i) d->raw_fds[i] = -1;
    d->negotiated_chunk = FX_Z63_DEBUG_FS_CHUNK;
    d->preimage_ok = fx_z63_debug_ctrl_runtime_words_ok() ? 1u : 0u;
    d->seek64 = find_card_seek64();
    fs->debug = d;
    return 1;
}

void fx_z63_debug_ctrl_free(FxPortState *s, FxZ63FeatureState *fs) {
    if (!fs || !fs->debug) return;
    fx_z63_dbg_raw_close_all(fs->debug);
    fx_z63_dbg_release_bulk(s, fs->debug);
    fx_port_release(fs->debug);
    fs->debug = 0;
}

static void cleanup_locked(FxPortState *s, FxZ63DebugControlState *d) {
    atomic_store(&d->io_session, 0u);
    d->mailbox_queued = 0u;
    d->pending_caps_id = 0u;
    atomic_store(&d->orphan_req_id, 0u);
    fx_z63_dbg_raw_close_all(d);
    fx_z63_dbg_release_bulk(s, d);
    /* PTP can still own buffers until disconnect completes. */
    atomic_store(&d->cleanup_pending, d->bulk_req || d->io_scratch);
}

void fx_z63_debug_ctrl_on_disconnect(FxPortState *s) {
    FxZ63DebugControlState *d = dbg_of(s);
    if (!d) return;
    /* Native disconnect notifies us before the generation changes. */
    FxPtp *p = fx_port_core_ptp(s);
    if (p) atomic_store(&d->revoked_session, atomic_load(&p->backend_session));
    if (dbg_lock(d)) {
        cleanup_locked(s, d);
        dbg_unlock(d);
    }
}

void fx_z63_debug_ctrl_on_revoke(FxPortState *s) { fx_z63_debug_ctrl_on_disconnect(s); }
void fx_z63_debug_ctrl_shutdown(FxPortState *s) { fx_z63_debug_ctrl_on_disconnect(s); }

int fx_z63_debug_ctrl_quiesced(FxPortState *s) {
    FxZ63DebugControlState *d = dbg_of(s);
    if (!d) return 1;
    if (!dbg_lock(d)) return 0;
    int idle = d->media_dir < 0 && !atomic_load(&d->owner_users) && !d->bulk_req && !d->io_scratch;
    for (uint32_t i = 0u; i < FX_Z63_DEBUG_FS_HANDLES; ++i)
        if (d->raw_fds[i] >= 0) idle = 0;
    dbg_unlock(d);
    return idle;
}

static int debug_owner_expected(FxPortState *s, FxZ63DebugControlState *d) {
    if (atomic_load_explicit(&d->owner_attached, memory_order_acquire)) return 1;
    FxZ63FeatureState *fs = fx_z63_fs(s);
    uint32_t slot = fs ? atomic_load_explicit(&fs->debug_slot, memory_order_acquire) : 0u;
    if (!slot || slot > 64u) return 0;
    uint64_t mask = UINT64_C(1) << (slot - 1u);
    if ((fs->isolated_slots | fs->stopping_slots) & mask) return 0;
    return (atomic_load(&fs->gate.next_mask) & atomic_load(&fs->gate.enabled_mask) &
            (UINT64_C(1) << 41)) != 0u;
}

int fx_z63_debug_ctrl_owns_queued(FxPortState *s, FxPtp *p) {
    FxZ63DebugControlState *d = dbg_of(s);
    if (!d || !p || !debug_session(s) || !debug_owner_expected(s, d)) return 0;
    if (atomic_load_explicit(&p->completed, memory_order_acquire)) return 0;
    uint16_t op = 0u;
    return !(fx_ptp_peek_queued_op(p, &op) == FX_PTP_OK && op != FX_PTP_Z63_DEBUG);
}

uint32_t fx_z63_debug_ctrl_backend_extra(FxPortState *s, uint16_t op, const uint8_t *in,
                                         uint32_t bytes, uint8_t *out, uint32_t *count,
                                         int *handled) {
    (void)s; (void)in; (void)bytes; (void)out;
    if (op != FX_PTP_Z63_DEBUG) return 0u;
    *handled = 1;
    *count = 0u;
    return FX_PTP_UNSUPPORTED; /* No WLM owner attached: fail closed cleanly. */
}

static int screen_authorized(FxPortState *s, FxZ63DebugControlState *d) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    return fs && atomic_load(&fs->gate.dev_mode) && d->preimage_ok &&
           atomic_load(&d->owner_attached) && !atomic_load(&d->cleanup_pending) &&
           fx_z63_dbg_io_active(s) && fx_z63_debug_ctrl_runtime_words_ok();
}

/* The submitting client, never the Port, releases its retained FS_CAPS reply.
 * The normal Core attach still rejects a new queued/running/retained job. */
static void prepare_screen_bulk(FxPortState *s, FxZ63DebugControlState *d, FxPtp *ptp) {
    uint8_t state[FX_PTP_CONTROL_BYTES];
    uint32_t id = d->pending_caps_id;
    if (!ptp || !screen_authorized(s, d) ||
        fx_z63_dbg_now_ms() - d->bulk_last_active_ms >= 1000u) {
        d->pending_caps_id = 0u;
        return;
    }
    uint32_t rc = fx_ptp_control(ptp, atomic_load(&d->io_session), id, FX_PTP_JOB_STATUS, state);
    if (rc == FX_PTP_BUSY) return;
    if (rc != FX_PTP_OK || fx_ptp_get32(state + 16u)) {
        d->pending_caps_id = 0u;
        return;
    }
    uint32_t job = fx_ptp_get32(state + 12u);
    if (job == FX_PTP_QUEUED || job == FX_PTP_DONE) return;
    d->pending_caps_id = 0u;
    if (job == FX_PTP_RELEASED && !d->bulk_req &&
        fx_z63_dbg_ensure_bulk(s, d, DBG_BULK_PAYLOAD_DEFAULT))
        d->screen_bulk = 1u;
}

void fx_z63_debug_ctrl_on_tick(FxPortState *s, uint64_t session, uint32_t generation, int enabled) {
    (void)session; (void)generation;
    FxZ63DebugControlState *d = dbg_of(s);
    if (!d) return;
    uint64_t live = enabled ? debug_session(s) : 0u;
    uint64_t bound = atomic_load(&d->io_session);
    if ((bound && live != bound) || atomic_load(&d->cleanup_pending)) {
        if (dbg_lock(d)) {
            if (!enabled || !fx_z63_dbg_io_active(s)) cleanup_locked(s, d);
            dbg_unlock(d);
        }
    }
    if (!live) return;
    FxPtp *ptp = fx_port_core_ptp(s);
    if (ptp && debug_owner_expected(s, d)) {
        uint16_t op = 0u;
        if (fx_ptp_peek_queued_op(ptp, &op) == FX_PTP_OK && op == FX_PTP_Z63_DEBUG) {
            uint32_t gen = 0u, req_id = 0u, copied = 0u, total = 0u;
            uint64_t sess = 0u;
            uint8_t hdr[4];
            if (fx_ptp_peek_request_head(ptp, &gen, &sess, &req_id, hdr, 0u, &copied, &total) == FX_PTP_OK) {
                uint32_t now = fx_z63_dbg_now_ms();
                if (atomic_load_explicit(&d->orphan_req_id, memory_order_acquire) != req_id ||
                    atomic_load_explicit(&d->orphan_session, memory_order_acquire) != sess) {
                    atomic_store_explicit(&d->orphan_req_id, req_id, memory_order_release);
                    atomic_store_explicit(&d->orphan_session, sess, memory_order_release);
                    atomic_store_explicit(&d->orphan_since_ms, now, memory_order_release);
                } else if (now - atomic_load_explicit(&d->orphan_since_ms, memory_order_acquire) >= DBG_ORPHAN_TIMEOUT_MS) {
                    (void)fx_ptp_drop_request(ptp, gen, sess, req_id);
                    atomic_store_explicit(&d->orphan_req_id, 0u, memory_order_release);
                }
            }
        }
    }
    if (dbg_lock(d)) {
        if (d->media_dir >= 0 && (!atomic_load(&fx_z63_fs(s)->gate.dev_mode) ||
            fx_port_media_removed() || fx_z63_dbg_now_ms() - d->media_last_ms >= DBG_BULK_IDLE_MS))
            fx_z63_dbg_close_dir(d);
        if (d->pending_caps_id) prepare_screen_bulk(s, d, ptp);
        /* A client can stop reading or request chunks out of order. Drop
         * its frozen frame promptly if a take starts between reads. */
        if (d->screen_pixels && fx_z63_dbg_screen_idle() != FX_Z63_DEBUG_OK)
            fx_z63_dbg_release_screen(d);
        if (d->bulk_req && fx_z63_dbg_now_ms() - d->bulk_last_active_ms >= DBG_BULK_IDLE_MS)
            fx_z63_dbg_release_bulk(s, d);
        dbg_unlock(d);
    }
}

static FxResult res_ptp_next(FxPortState *s, FxZ63DebugControlState *d,
                             const FxServiceRequest *q, FxServiceReply *a) {
    if (q->bytes) return FX_ARGUMENT;
    FxZ63DebugControlPtpRequest req;
    memset(&req, 0, sizeof(req));
    FxPtp *ptp = fx_port_core_ptp(s);
    uint32_t rc = FX_PTP_EMPTY;
    uint16_t qop = 0u;
    if (ptp && fx_ptp_peek_queued_op(ptp, &qop) == FX_PTP_OK && qop == FX_PTP_Z63_DEBUG) {
        uint32_t copied = 0u, total = 0u;
        rc = fx_ptp_peek_request_head(ptp, &req.generation, &req.session, &req.request_id,
                                      req.frame, FX_Z63_DEBUG_CONTROL_FRAME_MAX, &copied, &total);
        if (rc == FX_PTP_OK) {
            req.frame_bytes = total;
            if (total > FX_Z63_DEBUG_CONTROL_FRAME_MAX) req.reserved |= FX_Z63_DEBUG_CONTROL_FLAG_BULK;
            req.result = FX_PTP_OK;
            atomic_store_explicit(&d->orphan_req_id, 0u, memory_order_release);
        }
    }
    d->mailbox_queued = rc == FX_PTP_OK;
    memcpy(a->data, &req, sizeof(req));
    a->bytes = (uint32_t)sizeof(req);
    a->value[0] = rc;
    return FX_OK;
}

/* A queued mailbox cannot resize its own underlying buffers. Bind the
 * deferred allocation to the exact active 32 KiB capability request. */
static int negotiate_bulk(FxPortState *s, FxZ63DebugControlState *d, uint32_t want) {
    FxPtp *ptp = fx_port_core_ptp(s);
    if (!ptp) return 0;
    if (!d->bulk_req && d->mailbox_queued) {
        uint8_t head[FX_Z63_DEBUG_HEADER];
        uint64_t session = 0u;
        uint32_t generation = 0u, id = 0u, n = 0u;
        uint32_t rc = fx_ptp_peek_request(ptp, &generation, &session, &id, head, sizeof(head), &n);
        if (rc == FX_PTP_OK && n == sizeof(head) && id && generation == (session >> 32) &&
            session == atomic_load(&d->io_session) && want == DBG_BULK_PAYLOAD_DEFAULT &&
            !memcmp(head, "FDBG", 4u) &&
            fx_ptp_get32(head + 4u) == (FX_Z63_DEBUG_FS_CAPS << 16 | FX_Z63_DEBUG_PROTOCOL_VERSION) &&
            fx_ptp_get32(head + 8u) && fx_ptp_get32(head + 12u) == want &&
            !fx_ptp_get64(head + 16u) && !fx_ptp_get64(head + 24u) && screen_authorized(s, d)) {
            d->pending_caps_id = id;
            d->bulk_last_active_ms = fx_z63_dbg_now_ms();
        }
        return 0;
    }
    if (d->screen_bulk && !screen_authorized(s, d)) return 0;
    return fx_z63_dbg_ensure_bulk(s, d, want ? want : FX_Z63_DEBUG_FS_BULK_CHUNK_MAX);
}

static FxResult res_ptp_cmd(FxPortState *s, FxZ63DebugControlState *d, uint32_t cmd,
                            const FxServiceRequest *q, FxServiceReply *a) {
    if (cmd == FX_Z63_DBG_IO_PTP_NEXT) return res_ptp_next(s, d, q, a);
    if (cmd == FX_Z63_DBG_IO_PTP_COMMIT) {
        if (q->bytes != sizeof(FxZ63DebugControlPtpCommit)) return FX_ARGUMENT;
        FxZ63DebugControlPtpCommit cm;
        memcpy(&cm, q->data, sizeof(cm));
        if (cm.payload_bytes > FX_Z63_DEBUG_CONTROL_PAYLOAD_MAX) return FX_ARGUMENT;
        FxPtp *ptp = fx_port_core_ptp(s);
        a->value[0] = ptp ? fx_ptp_commit_request(ptp, cm.generation, cm.session, cm.request_id,
                                                  cm.payload, cm.payload_bytes, cm.status) : FX_PTP_CLOSED;
        return FX_OK;
    }
    if (cmd == FX_Z63_DBG_IO_PTP_DROP) {
        if (q->bytes != sizeof(FxZ63DebugControlPtpDrop)) return FX_ARGUMENT;
        FxZ63DebugControlPtpDrop dr;
        memcpy(&dr, q->data, sizeof(dr));
        FxPtp *ptp = fx_port_core_ptp(s);
        a->value[0] = ptp ? fx_ptp_drop_request(ptp, dr.generation, dr.session, dr.request_id) : FX_PTP_CLOSED;
        return FX_OK;
    }
    if (q->bytes != sizeof(FxZ63DebugControlCall)) return FX_ARGUMENT;
    FxZ63DebugControlCall call;
    memcpy(&call, q->data, sizeof(call));
    uint32_t granted = FX_Z63_DEBUG_FS_CHUNK, flags = 0u;
    if (call.command != cmd || call.arg1 || call.bytes || call.address) return FX_ARGUMENT;
    if (negotiate_bulk(s, d, call.arg0)) {
        granted = d->negotiated_chunk;
        flags = d->screen_bulk ? FX_Z63_DEBUG_FS_CAPS_FLAG_READ_BULK :
                FX_Z63_DEBUG_FS_CAPS_FLAG_READ_BULK | FX_Z63_DEBUG_FS_CAPS_FLAG_WRITE_BULK |
                FX_Z63_DEBUG_FS_CAPS_FLAG_UNBOUNDED_READ | FX_Z63_DEBUG_FS_CAPS_FLAG_DIAG_AUDIT_BULK;
    }
    dbg_put32(a->data + 0, granted);
    dbg_put32(a->data + 4, flags ? d->bulk_payload_cap : 0u);
    dbg_put32(a->data + 8, flags);
    dbg_put32(a->data + 12, 0u);
    a->bytes = 16u;
    return FX_OK;
}

static FxResult res_attach_detach(FxPortState *s, FxZ63DebugControlState *d,
                                  uint32_t op, uint64_t token, uint64_t *cookie) {
    if (op == FX_RESOURCE_ATTACH) {
        uint64_t expected = 0u;
        if (!token) return FX_ARGUMENT;
        if (!atomic_compare_exchange_strong_explicit(&d->owner_token, &expected, token,
                memory_order_acq_rel, memory_order_acquire) && expected != token)
            return FX_BUSY;
        atomic_store_explicit(&d->owner_attached, 1u, memory_order_release);
        d->preimage_ok = fx_z63_debug_ctrl_runtime_words_ok() ? 1u : 0u;
        *cookie = token;
        return FX_OK;
    }
    if (atomic_load_explicit(&d->owner_token, memory_order_acquire) == token) {
        atomic_store_explicit(&d->owner_attached, 0u, memory_order_release);
        atomic_store_explicit(&d->owner_token, 0u, memory_order_release);
        if (dbg_lock(d)) {
            cleanup_locked(s, d);
            dbg_unlock(d);
        }
    }
    *cookie = 0u;
    return FX_OK;
}

static FxResult dispatch_locked(FxPortState *s, FxZ63DebugControlState *d,
                                const FxServiceRequest *q, FxServiceReply *a) {
    uint32_t cmd = (uint32_t)q->arg[2];
    a->bytes = 0u;
    a->value[0] = FX_Z63_DEBUG_OK;
    if (cmd >= FX_Z63_DBG_IO_PTP_NEXT && cmd <= FX_Z63_DBG_IO_PTP_CAPS)
        return res_ptp_cmd(s, d, cmd, q, a);
    if (cmd == FX_Z63_DBG_IO_BULK_WRITE_FD || cmd == FX_Z63_DBG_IO_BULK_READ_FD_COMMIT ||
        cmd == FX_Z63_DBG_IO_SCREEN_READ_COMMIT) {
        if (q->bytes != sizeof(FxZ63DebugBulkFd)) return FX_ARGUMENT;
        FxZ63DebugBulkFd bf;
        memcpy(&bf, q->data, sizeof(bf));
        if (bf.session != atomic_load(&d->io_session)) return FX_STATE;
        /* No extra file-transfer authority from the screen negotiation.
         * WLM 0.3.3 routes even legacy 512-byte file reads through BULK_READ. */
        if (d->screen_bulk && (cmd == FX_Z63_DBG_IO_BULK_WRITE_FD ||
            (cmd == FX_Z63_DBG_IO_BULK_READ_FD_COMMIT && bf.length > FX_Z63_DEBUG_FS_CHUNK))) {
            a->value[0] = FX_Z63_DEBUG_DENIED;
            return FX_OK;
        }
        bf.opcode = cmd;
        uint32_t ptp_rc = FX_PTP_OK;
        a->value[0] = cmd == FX_Z63_DBG_IO_SCREEN_READ_COMMIT
            ? fx_z63_dbg_screen_read(s, d, &bf, &ptp_rc)
            : fx_z63_dbg_exec_bulk_fd(s, d, &bf, &ptp_rc);
        a->value[1] = ptp_rc;
        return FX_OK;
    }
    if (q->bytes != sizeof(FxZ63DebugControlCall)) return FX_ARGUMENT;
    FxZ63DebugControlCall call;
    memcpy(&call, q->data, sizeof(call));
    if (call.command != cmd || call.bytes > sizeof(call.payload)) return FX_ARGUMENT;
    uint32_t ob = 0u;
    int is_fs = (cmd >= FX_Z63_DBG_IO_FS_STAT && cmd <= FX_Z63_DBG_IO_FS_DIR) ||
                cmd == FX_Z63_DBG_IO_FS_DIGEST_FD;
    a->value[0] = is_fs
        ? fx_z63_dbg_exec_fs_io(s, d, &call, a->data, FX_SERVICE_BYTES, &ob)
        : fx_z63_dbg_exec_sys_io(s, d, &call, a->data, FX_SERVICE_BYTES, &ob);
    a->bytes = ob;
    return FX_OK;
}

FxResult fx_z63_debug_ctrl_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                    FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                    const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx; (void)b; (void)owner;
    FxPortState *s = fx_port_state();
    FxZ63DebugControlState *d = dbg_of(s);
    if (!s || !d || !cookie) return FX_STATE;
    if (op == FX_RESOURCE_ATTACH || op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
        return res_attach_detach(s, d, op, token, cookie);
    if (op != FX_RESOURCE_CALL || !q || !a) return FX_ARGUMENT;
    if (!token || *cookie != token || atomic_load_explicit(&d->owner_token, memory_order_acquire) != token) return FX_STALE;

    if (!dbg_lock(d)) return FX_BUSY;
    uint64_t live = debug_session(s);
    uint32_t cmd = (uint32_t)q->arg[2];
    if (live != atomic_load(&d->io_session)) {
        cleanup_locked(s, d);
        if (cmd == FX_Z63_DBG_IO_PTP_NEXT && !q->bytes && !atomic_load(&d->cleanup_pending))
            atomic_store(&d->io_session, live);
    }
    FxResult rc = FX_STATE;
    if (atomic_load(&d->owner_token) == token &&
        (cmd == FX_Z63_DBG_IO_STATUS || (live && live == atomic_load(&d->io_session)))) {
        atomic_fetch_add(&d->owner_users, 1u);
        rc = dispatch_locked(s, d, q, a);
        atomic_fetch_sub(&d->owner_users, 1u);
    }
    if (live != debug_session(s) || atomic_load(&d->owner_token) != token) {
        cleanup_locked(s, d);
        rc = FX_STATE;
    }
    dbg_unlock(d);
    return rc;
}
