#include "z63_callbacks.h"

#include "../../../card_boot_native.h"
#include "fenestra_memory.h"

#define Z63_CALLBACK_SLOTS 8u

typedef struct {
    _Atomic uint32_t attached;
    _Atomic uint32_t owner;
    _Atomic uint32_t generation;
    _Atomic uint32_t request_sequence;
    _Atomic uint32_t request_kind;
    _Atomic uint32_t request_arg0;
    _Atomic uint32_t request_arg1;
    _Atomic uint32_t claimed_sequence;
    _Atomic uint32_t ack_sequence;
    _Atomic int32_t ack_result;
} CallbackSlot;

static CallbackSlot slots[Z63_CALLBACK_SLOTS];

static CallbackSlot *slot_of(uint32_t feature)
{
    return feature >= 1u && feature <= Z63_CALLBACK_SLOTS
        ? &slots[feature - 1u] : 0;
}

static int owner_matches(const CallbackSlot *slot, const FxPlatformOwner *owner)
{
    return slot && owner &&
        atomic_load_explicit(&slot->owner, memory_order_acquire) == owner->owner &&
        atomic_load_explicit(&slot->generation, memory_order_acquire) == owner->generation;
}

int fx_z63_callback_attached(uint32_t feature)
{
    CallbackSlot *slot = slot_of(feature);
    return slot && atomic_load_explicit(&slot->attached, memory_order_acquire) != 0u;
}

FxResult fx_z63_callback_call(uint32_t feature, uint32_t kind,
                              uint32_t arg0, uint32_t arg1, uint32_t timeout_ms)
{
    int32_t sequence = fx_z63_callback_post(feature, kind, arg0, arg1);
    if (sequence < 0)
        return (FxResult)(-sequence);
    for (uint32_t waited = 0u; waited <= timeout_ms; ++waited) {
        FxResult result = fx_z63_callback_result(feature, (uint32_t)sequence);
        if (result != FX_BUSY)
            return result;
        if (waited == timeout_ms)
            break;
        if (fx_card_boot_wait_ms(0, 1u) != FX_OK)
            return FX_INTERRUPTED;
    }
    return FX_TIMEOUT;
}

int32_t fx_z63_callback_post(uint32_t feature, uint32_t kind,
                             uint32_t arg0, uint32_t arg1)
{
    CallbackSlot *slot = slot_of(feature);
    if (!slot || !kind)
        return -(int32_t)FX_ARGUMENT;
    if (!atomic_load_explicit(&slot->attached, memory_order_acquire))
        return -(int32_t)FX_CAPABILITY;

    uint32_t sequence = atomic_load_explicit(&slot->request_sequence,
                                             memory_order_relaxed) + 1u;
    if (!sequence)
        return -(int32_t)FX_BUDGET;
    atomic_store_explicit(&slot->request_kind, kind, memory_order_relaxed);
    atomic_store_explicit(&slot->request_arg0, arg0, memory_order_relaxed);
    atomic_store_explicit(&slot->request_arg1, arg1, memory_order_relaxed);
    atomic_store_explicit(&slot->request_sequence, sequence, memory_order_release);
    return (int32_t)sequence;
}

/* FX_BUSY while the plugin has not acknowledged this sequence yet. */
FxResult fx_z63_callback_result(uint32_t feature, uint32_t sequence)
{
    CallbackSlot *slot = slot_of(feature);
    if (!slot || !sequence)
        return FX_ARGUMENT;
    if (atomic_load_explicit(&slot->ack_sequence, memory_order_acquire) != sequence)
        return FX_BUSY;
    return (FxResult)atomic_load_explicit(&slot->ack_result, memory_order_acquire);
}

static FxResult attach(const FxPlatformOwner *owner, uint32_t feature)
{
    CallbackSlot *slot = slot_of(feature);
    if (!slot || !owner)
        return FX_ARGUMENT;
    uint32_t attached = atomic_load_explicit(&slot->attached, memory_order_acquire);
    if (attached && !owner_matches(slot, owner))
        return FX_BUSY;
    atomic_store_explicit(&slot->owner, owner->owner, memory_order_relaxed);
    atomic_store_explicit(&slot->generation, owner->generation, memory_order_relaxed);
    atomic_store_explicit(&slot->attached, 1u, memory_order_release);
    return FX_OK;
}

static FxResult poll(const FxPlatformOwner *owner, uint32_t feature,
                     FxServiceReply *reply)
{
    CallbackSlot *slot = slot_of(feature);
    if (!slot || !owner || !reply)
        return FX_ARGUMENT;
    if (!owner_matches(slot, owner))
        return FX_BUSY;
    uint32_t sequence = atomic_load_explicit(&slot->request_sequence,
                                             memory_order_acquire);
    if (!sequence ||
        atomic_load_explicit(&slot->claimed_sequence, memory_order_acquire) == sequence)
        return FX_OK;
    atomic_store_explicit(&slot->claimed_sequence, sequence, memory_order_release);
    reply->value[0] = sequence;
    reply->value[1] = atomic_load_explicit(&slot->request_kind,
                                           memory_order_acquire);
    reply->value[2] = atomic_load_explicit(&slot->request_arg0,
                                           memory_order_acquire);
    reply->value[3] = atomic_load_explicit(&slot->request_arg1,
                                           memory_order_acquire);
    return FX_OK;
}

static FxResult acknowledge(const FxPlatformOwner *owner, uint32_t feature,
                            uint32_t sequence, int32_t result)
{
    CallbackSlot *slot = slot_of(feature);
    if (!slot || !owner || !sequence)
        return FX_ARGUMENT;
    if (!owner_matches(slot, owner))
        return FX_BUSY;
    if (atomic_load_explicit(&slot->claimed_sequence, memory_order_acquire) != sequence)
        return FX_STALE;
    atomic_store_explicit(&slot->ack_result, result, memory_order_relaxed);
    atomic_store_explicit(&slot->ack_sequence, sequence, memory_order_release);
    return FX_OK;
}

static FxResult detach(const FxPlatformOwner *owner, uint32_t feature)
{
    CallbackSlot *slot = slot_of(feature);
    if (!slot || !owner)
        return FX_ARGUMENT;
    if (!atomic_load_explicit(&slot->attached, memory_order_acquire))
        return FX_OK;
    if (!owner_matches(slot, owner))
        return FX_BUSY;
    uint32_t sequence = atomic_load_explicit(&slot->request_sequence,
                                             memory_order_acquire);
    if (sequence &&
        atomic_load_explicit(&slot->ack_sequence, memory_order_acquire) != sequence) {
        atomic_store_explicit(&slot->ack_result, (int32_t)FX_INTERRUPTED,
                              memory_order_relaxed);
        atomic_store_explicit(&slot->ack_sequence, sequence, memory_order_release);
    }
    atomic_store_explicit(&slot->attached, 0u, memory_order_release);
    atomic_store_explicit(&slot->owner, 0u, memory_order_relaxed);
    atomic_store_explicit(&slot->generation, 0u, memory_order_relaxed);
    return FX_OK;
}

void z63_svc_callbacks_release(const FxPlatformOwner *owner)
{
    for (uint32_t feature = 1u; feature <= Z63_CALLBACK_SLOTS; ++feature)
        (void)detach(owner, feature);
}

FxResult z63_svc_callbacks_call(const FxPlatformOwner *owner,
                                const FxServiceRequest *request,
                                FxServiceReply *reply)
{
    if (!owner || !request || !reply || request->arg[3] || request->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    FxResult result = FX_ARGUMENT;
    uint32_t operation = (uint32_t)request->arg[2];
    if (operation == FX_Z63_CB_ATTACH || operation == FX_Z63_CB_POLL ||
        operation == FX_Z63_CB_DETACH) {
        if (request->bytes != (uint32_t)sizeof(FxZ63CallbackFeature))
            return FX_ARGUMENT;
        FxZ63CallbackFeature value;
        memcpy(&value, request->data, sizeof(value));
        if (value.reserved)
            return FX_ARGUMENT;
        if (operation == FX_Z63_CB_ATTACH)
            result = attach(owner, value.feature);
        else if (operation == FX_Z63_CB_POLL)
            result = poll(owner, value.feature, reply);
        else
            result = detach(owner, value.feature);
        return result;
    }
    if (operation == FX_Z63_CB_ACK) {
        if (request->bytes != (uint32_t)sizeof(FxZ63CallbackAck))
            return FX_ARGUMENT;
        FxZ63CallbackAck value;
        memcpy(&value, request->data, sizeof(value));
        if (value.reserved)
            return FX_ARGUMENT;
        return acknowledge(owner, value.feature, value.sequence,
                           (int32_t)value.result);
    }
    return FX_ARGUMENT;
}
