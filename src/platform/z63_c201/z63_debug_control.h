#ifndef FENESTRA_Z63_DEBUG_CONTROL_H
#define FENESTRA_Z63_DEBUG_CONTROL_H

#include "z63_features.h"
#include "fenestra_debug_control.h"

/* Thin Port-only state: ZERO .data/.bss, ZERO business logic state.
 * Logs, triggers, config[8], probe[256], card_fs session, and caches all
 * live in the EL0 debug_bridge.wlm module. */
typedef struct FxZ63DebugControlState {
    _Atomic uint32_t lock;
    _Atomic uint32_t owner_attached, owner_users, cleanup_pending;
    _Atomic uint64_t owner_token;
    _Atomic uint64_t revoked_session, io_session;
    _Atomic uint32_t orphan_req_id;
    uint32_t pending_caps_id; /* guarded by the debug lock */
    _Atomic uint64_t orphan_session;
    _Atomic uint32_t orphan_since_ms;
    int32_t raw_fds[FX_Z63_DEBUG_FS_HANDLES];
    uint8_t raw_modes[FX_Z63_DEBUG_FS_HANDLES];
    uint8_t media_files[FX_Z63_DEBUG_FS_HANDLES];
    int32_t media_dir;
    uint32_t media_cursor, media_last_ms;
    char media_path[FX_Z63_DEBUG_FS_MAX_NAME + 1u];
    uint8_t screen_bulk, mailbox_queued;
    uint32_t preimage_ok;
    uint32_t negotiated_chunk;
    uint32_t bulk_payload_cap;
    uint32_t bulk_last_active_ms;
    uint8_t *bulk_req;
    uint8_t *bulk_resp;
    uint8_t *bulk_comp;
    uint8_t *io_scratch;
    uint32_t io_scratch_cap;
    uint8_t *screen_pixels;
    uint32_t screen_token;
    uint32_t (*seek64)(int32_t fd, int64_t off, uint32_t whence, uint64_t *pos);
} FxZ63DebugControlState;

int fx_z63_debug_ctrl_init(FxZ63FeatureState *fs);
void fx_z63_debug_ctrl_free(FxPortState *s, FxZ63FeatureState *fs);
int fx_z63_debug_ctrl_runtime_words_ok(void);
void fx_z63_debug_ctrl_on_disconnect(FxPortState *s);
void fx_z63_debug_ctrl_on_revoke(FxPortState *s);
void fx_z63_debug_ctrl_on_tick(FxPortState *s, uint64_t session, uint32_t generation, int enabled);
int fx_z63_debug_ctrl_quiesced(FxPortState *s);
int fx_z63_debug_ctrl_owns_queued(FxPortState *s, FxPtp *p);
uint32_t fx_z63_debug_ctrl_backend_extra(FxPortState *s, uint16_t op, const uint8_t *in,
                                         uint32_t bytes, uint8_t *out, uint32_t *count,
                                         int *handled);
void fx_z63_debug_ctrl_shutdown(FxPortState *s);

FxResult fx_z63_debug_ctrl_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                    FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                    const FxServiceRequest *q, FxServiceReply *a);

#endif
