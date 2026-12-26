/* Fn3-only producer for camera.plugin.callback v1. The module polls on
 * its own worker, so neither the UI nor an input handler waits for a reply. */
#ifndef FX_Z63_FN3_CALLBACK_H
#define FX_Z63_FN3_CALLBACK_H
#include "../z63_features.h"

extern int fx_z63_app_ready(void);
enum { FN3_BOOT = 20u, FN3_RESTORE = 21u, FN3_ARM = 22u };

static inline int fn3_requested(FxZ63FeatureState *fs)
{
    if (!fs || !fx_z63_app_ready() || fx_port_media_removed() ||
        !atomic_load(&fs->gate.booted) || !atomic_load(&fs->gate.master_on)) return 0;
    uint32_t code = fx_z63_gate_lookup_code(fs, "fn3.gate");
    if (!code || !fx_z63_gate_get_feature(fs, code)) return 0;
#if defined(__aarch64__) && defined(FX_Z63_SHUTDOWN_CLEANUP)
    if (fx_card_port_boot_status() != FX_CARD_MOUNT_READY) return 0;
#endif
    return 1;
}

static inline void fn3_new_attachment(FxZ63CallbackSlot *slot)
{
    /* Retire any previous owner's request but never reuse its sequence. */
    uint32_t previous = atomic_load(&slot->req_seq);
    atomic_store(&slot->claimed_seq, previous);
    atomic_store(&slot->ack_seq, previous);
    atomic_store(&slot->req_kind, 0u);
    atomic_store(&slot->ack_result, 0);
    atomic_store(&slot->req_arg0, 0u);
    atomic_store(&slot->req_arg1, 0u);
}

static inline void fn3_post_transition(FxZ63FeatureState *fs, FxZ63CallbackSlot *slot)
{
    uint32_t seq = atomic_load(&slot->req_seq);
    if (atomic_load(&slot->ack_seq) != seq) return;
    uint32_t prior = atomic_load(&slot->req_kind);
    int enabled = fn3_requested(fs);
    if (enabled == (prior == FN3_BOOT || prior == FN3_ARM)) return;
    uint32_t kind = enabled ? (prior ? FN3_ARM : FN3_BOOT) : FN3_RESTORE;
    atomic_store(&slot->req_kind, kind);
    atomic_store(&slot->req_seq, seq == UINT32_MAX ? 1u : seq + 1u);
}

static inline int fn3_matching_ack(FxZ63CallbackSlot *slot, uint32_t seq)
{
    return atomic_load(&slot->attached) == 1u && seq && seq == atomic_load(&slot->req_seq) &&
           seq == atomic_load(&slot->claimed_seq) && seq != atomic_load(&slot->ack_seq);
}

static inline int fn3_callback_owned(const FxPlatformOwner *owner)
{
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!owner || !fn3_requested(fs)) return 0;
    const FxZ63CallbackSlot *sl = &fs->callbacks[FX_Z63_CB_FN3 - 1u];
    uint32_t kind = atomic_load(&sl->req_kind);
    return atomic_load(&sl->attached) == 1u && atomic_load(&sl->owner) == owner->owner &&
           atomic_load(&sl->generation) == owner->generation &&
           (kind == FN3_BOOT || kind == FN3_ARM) && atomic_load(&sl->req_seq) &&
           atomic_load(&sl->claimed_seq) == atomic_load(&sl->req_seq) &&
           (atomic_load(&sl->ack_seq) != atomic_load(&sl->req_seq) || !atomic_load(&sl->ack_result));
}
#endif
