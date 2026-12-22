#ifndef FENESTRA_Z63_C201_DEBUG_BRIDGE_H
#define FENESTRA_Z63_C201_DEBUG_BRIDGE_H
#include "z63_debug_bridge.h"
#include "fenestra_weak.h"
#include "port.h"
#include "fenestra_services.h"

void fx_z63_debug_prepare(FxZ63PortState *);
void fx_z63_debug_set_preimage(FxZ63PortState *, int ready);
void fx_z63_debug_session_changed(FxZ63PortState *);
/* Host-regression compatibility hook only; production uses the control binding. */
uint32_t fx_z63_debug_port_request(FxZ63PortState *, const uint8_t *, uint32_t,
                                   uint8_t *, uint32_t *);
int fx_z63_debug_runtime_words_ok(void);
void fx_z63_debug_disable_locked(FxZ63PortState *, const char *reason);
void fx_z63_debug_fs_abort(FxZ63PortState *);
/* Non-blocking cleanup of a pending abort; call without debug_lock held. */
void fx_z63_debug_fs_drain(FxZ63PortState *);
int fx_z63_debug_card_lock(FxZ63PortState *);
void fx_z63_debug_card_unlock(FxZ63PortState *);
uint32_t fx_z63_debug_fs_epoch(void);
void fx_z63_debug_fill_backend(FxZ63PortState *, FxZ63DebugBackend *);
FxResult fx_z63_debug_control_resource(FxZ63PortState *, uint32_t, FxPlatformOwner *,
                                       uint64_t, uint64_t *, const FxServiceRequest *,
                                       FxServiceReply *);
FxResult fx_z63_debug_resource(FxZ63PortState *, uint32_t, FxPlatformOwner *,
                               uint64_t, uint64_t *, const FxServiceRequest *,
                               FxServiceReply *);
int fx_z63_debug_arm(FxZ63PortState *);
int fx_z63_debug_write_arm(FxZ63PortState *, int);
void fx_z63_debug_revoke(FxZ63PortState *);
void fx_z63_debug_shutdown(FxZ63PortState *);
void fx_z63_debug_orphan_poll(FxZ63PortState *);
/* True when the debug bridge is enabled, attached and recently active so the
 * module worker uses its responsive poll cadence instead of 100 ms idle sleep. */
int fx_z63_debug_busy_poll(void);
void fx_z63_debug_note_activity(void);
uint32_t fx_z63_debug_negotiated_chunk(void);
uint32_t fx_z63_debug_fs_caps_negotiate(FxZ63PortState *, uint32_t host_max,
                                        FxZ63DebugFsCaps *out);
void fx_z63_debug_ext_poll(FxZ63PortState *);
void fx_z63_debug_ext_release(FxZ63PortState *);
FX_WEAK_DECL(void, fx_z63_debug_dir_cache_release, (FxZ63PortState *));
FX_WEAK_DECL(uint32_t, fx_z63_debug_raw_dir_page, (FxZ63PortState *, const char *dir, uint32_t cursor,
                                   uint32_t limit, FxZ63DebugFsListEntry *entries,
                                   uint32_t *count, uint32_t *total));
/* Borrow the currently allocated bulk scratch buffer (or NULL when inactive). */
uint8_t *fx_z63_debug_io_scratch(uint32_t *cap_out);
/* Best-effort APP_READY diagnostic export to FENESTRA\DIAG.TXT. */
uint32_t fx_z63_diag_dump_now(FxZ63PortState *);
uint32_t fx_z63_diag_last_step(void);
#endif
