#include "ai_models.h"
#include "port.h"

int fx_z63_ai_subject_slot(uint32_t subject)
{
    switch (subject) {
    case FX_Z63_AI_PEOPLE:   return (int)Z63_IPU_SLOT_PEOPLE;
    case FX_Z63_AI_ANIMAL:   return (int)Z63_IPU_SLOT_ANIMAL;
    case FX_Z63_AI_BIRD:     return (int)Z63_IPU_SLOT_BIRD;
    case FX_Z63_AI_VEHICLE:  return (int)Z63_IPU_SLOT_VEHICLE;
    case FX_Z63_AI_AIRPLANE: return (int)Z63_IPU_SLOT_AIRPLANE;
    default:                 return -1;
    }
}

static uint32_t slot_bit(uint32_t slot)
{
    return slot < Z63_IPU_SLOT_COUNT ? (UINT32_C(1) << slot) : 0u;
}

static void put_path(char path[64], const char *name)
{
    static const char prefix[] = Z63_ASSETS_MODEL_DIR;
    uint32_t n = 0u;
    while (prefix[n] && n + 1u < 64u) {
        path[n] = prefix[n];
        n++;
    }
    while (name && *name && n + 1u < 64u)
        path[n++] = *name++;
    path[n] = '\0';
}

static void legacy_path(uint32_t model_id, char path[64])
{
    char name[24];
    uint32_t digits[10];
    uint32_t count = 0u;
    uint32_t pos = 0u;
    static const char lead[] = "TEST";
    for (uint32_t i = 0u; i < 4u; ++i)
        name[pos++] = lead[i];
    do {
        digits[count++] = model_id % 10u;
        model_id /= 10u;
    } while (model_id && count < 10u);
    while (count)
        name[pos++] = (char)('0' + digits[--count]);
    name[pos++] = '.';
    name[pos++] = 'B';
    name[pos++] = 'I';
    name[pos++] = 'N';
    name[pos] = '\0';
    put_path(path, name);
}

void fx_z63_ai_init(FxZ63AiModels *state)
{
    if (!state)
        return;
    atomic_init(&state->subject, (uint32_t)FX_Z63_AI_AUTO);
    for (uint32_t s = 0u; s < Z63_IPU_SLOT_COUNT; ++s)
        atomic_init(&state->variants[s], (uint32_t)Z63_IPU_VARIANT_STOCK);
    atomic_init(&state->active_mask, 0u);
    atomic_init(&state->last_result, (uint32_t)FX_OK);
    state->last_detail = 0u;
}

void fx_z63_ai_reset(FxZ63PortState *port)
{
    if (!port)
        return;
    atomic_store_explicit(&port->ai.subject, (uint32_t)FX_Z63_AI_AUTO,
                          memory_order_release);
    for (uint32_t s = 0u; s < Z63_IPU_SLOT_COUNT; ++s)
        atomic_store_explicit(&port->ai.variants[s],
                              (uint32_t)Z63_IPU_VARIANT_STOCK,
                              memory_order_release);
    atomic_store_explicit(&port->ai.active_mask, 0u, memory_order_release);
    atomic_store_explicit(&port->ai.last_result, (uint32_t)FX_OK,
                          memory_order_release);
    port->ai.last_detail = 0u;
    port->assets_last_detail = 0u;
}

int fx_z63_ai_allowed(const FxZ63PortState *port)
{
    if (!port)
        return 0;
    if (port->fenestra_allowed_fn)
        return port->fenestra_allowed_fn(&port->fenestra_adapter,
                                         "ai_model_switch") != 0;
    if (atomic_load_explicit(&port->fenestra_gate_enforced,
                             memory_order_acquire))
        return 0;
    return atomic_load_explicit(&port->fenestra_master_on,
                                memory_order_acquire) != 0u;
}

uint32_t fx_z63_ai_subject(const FxZ63PortState *port)
{
    if (!port)
        return (uint32_t)FX_Z63_AI_OFF;
    uint32_t subject = atomic_load_explicit(&port->ai.subject,
                                            memory_order_acquire);
    return subject < FX_Z63_AI_SUBJECT_COUNT ? subject : FX_Z63_AI_OFF;
}

uint32_t fx_z63_ai_variant(const FxZ63PortState *port, uint32_t slot)
{
    if (!port || slot >= Z63_IPU_SLOT_COUNT)
        return (uint32_t)Z63_IPU_VARIANT_STOCK;
    uint32_t variant = atomic_load_explicit(&port->ai.variants[slot],
                                            memory_order_acquire);
    return z63_ipu_variant_valid((z63_ipu_slot_t)slot,
                                 (z63_ipu_variant_t)variant)
               ? variant
               : (uint32_t)Z63_IPU_VARIANT_STOCK;
}

static FxResult ipu_result(int rc)
{
    if (rc >= 0)
        return FX_OK;
    switch (rc) {
    case Z63_IPU_ERR_NOT_READY:
        return FX_STATE;
    case Z63_IPU_ERR_BUSY:
        return FX_BUSY;
    case Z63_IPU_ERR_BAD_POOL:
    case Z63_IPU_ERR_BAD_HDR:
    case Z63_IPU_ERR_BAD_CRC:
    case Z63_IPU_ERR_CMD_MISMATCH:
    case Z63_IPU_ERR_POOL_RANGE:
    case Z63_IPU_ERR_DESC_RANGE:
    case Z63_IPU_ERR_ENTRY_COUNT:
    case Z63_IPU_ERR_PCNNP_OFF:
    case Z63_IPU_ERR_ENTRY_TABLE:
    case Z63_IPU_ERR_ROM_HDR:
    case Z63_IPU_ERR_SLOT_RANGE:
    case Z63_IPU_ERR_SLOT_HDR:
    case Z63_IPU_ERR_ENTRY_MISS:
        return FX_CAPABILITY;
    default:
        return FX_IO;
    }
}

static void note_result(FxZ63PortState *port, int rc, FxResult result)
{
    if (rc < 0)
        port->assets_last_detail =
            Z63_ASSETS_DETAIL_MODEL_BASE + (uint32_t)(-rc);
    port->ai.last_detail = port->assets_last_detail;
    atomic_store_explicit(&port->ai.last_result, (uint32_t)result,
                          memory_order_release);
}

static FxResult restore_slot(FxZ63PortState *port, uint32_t slot)
{
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b)
        return FX_STATE;
    int rc = z63_ipu_restore_stock(&b->model, (z63_ipu_slot_t)slot);
    FxResult result = ipu_result(rc);
    if (result == FX_OK) {
        atomic_fetch_and_explicit(&port->ai.active_mask, ~slot_bit(slot),
                                  memory_order_acq_rel);
        atomic_store_explicit(&port->ai.variants[slot],
                              (uint32_t)Z63_IPU_VARIANT_STOCK,
                              memory_order_release);
    }
    note_result(port, rc, result);
    return result;
}

static FxResult apply_variant(FxZ63PortState *port, uint32_t slot,
                              uint32_t variant)
{
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!b)
        return FX_STATE;
    if (variant == Z63_IPU_VARIANT_STOCK)
        return restore_slot(port, slot);

    const z63_ipu_spec_t *spec = z63_ipu_get_spec((z63_ipu_slot_t)slot);
    if (!spec || !z63_ipu_variant_valid((z63_ipu_slot_t)slot,
                                        (z63_ipu_variant_t)variant))
        return FX_ARGUMENT;

    char path[64];
    const char *name = z63_ipu_variant_filename((z63_ipu_slot_t)slot,
                                                (z63_ipu_variant_t)variant);
    if (!name)
        return FX_ARGUMENT;
    put_path(path, name);
    int rc = z63_ipu_apply_variant_file(&b->model, (z63_ipu_slot_t)slot,
                                        (z63_ipu_variant_t)variant, path);
    if (rc == Z63_IPU_ERR_IO) {
        legacy_path(spec->model_id, path);
        rc = z63_ipu_apply_variant_file(&b->model, (z63_ipu_slot_t)slot,
                                        (z63_ipu_variant_t)variant, path);
    }
    if (rc != Z63_IPU_OK) {
        (void)z63_ipu_restore_stock(&b->model, (z63_ipu_slot_t)slot);
        atomic_fetch_and_explicit(&port->ai.active_mask, ~slot_bit(slot),
                                  memory_order_acq_rel);
        atomic_store_explicit(&port->ai.variants[slot],
                              (uint32_t)Z63_IPU_VARIANT_STOCK,
                              memory_order_release);
        FxResult result = ipu_result(rc);
        note_result(port, rc, result);
        return result;
    }
    atomic_store_explicit(&port->ai.variants[slot], variant,
                          memory_order_release);
    atomic_fetch_or_explicit(&port->ai.active_mask, slot_bit(slot),
                             memory_order_acq_rel);
    note_result(port, rc, FX_OK);
    return FX_OK;
}

int fx_z63_ai_restore_all(FxZ63PortState *port)
{
    z63_assets_backend_t *b = fx_z63_assets_backend(port);
    if (!port || !b)
        return FX_STATE;
    int rc = z63_ipu_restore_all_stock(&b->model);
    FxResult result = ipu_result(rc);
    if (result == FX_OK)
        atomic_store_explicit(&port->ai.active_mask, 0u,
                              memory_order_release);
    note_result(port, rc, result);
    return (int)result;
}

int fx_z63_ai_select_subject(FxZ63PortState *port, uint32_t subject)
{
    if (!port || subject >= FX_Z63_AI_SUBJECT_COUNT)
        return FX_ARGUMENT;
    if (!fx_z63_ai_allowed(port)) {
        fx_z63_ai_reset(port);
        return fx_z63_ai_restore_all(port);
    }
    atomic_store_explicit(&port->ai.subject, subject, memory_order_release);

    int target = fx_z63_ai_subject_slot(subject);
    FxResult first = FX_OK;
    uint32_t mask = atomic_load_explicit(&port->ai.active_mask,
                                         memory_order_acquire);
    for (uint32_t s = 0u; s < Z63_IPU_SLOT_COUNT; ++s) {
        if ((mask & slot_bit(s)) && (int)s != target) {
            FxResult r = restore_slot(port, s);
            if (r != FX_OK && first == FX_OK)
                first = r;
        }
    }
    if (target < 0)
        return (int)first;
    uint32_t variant = fx_z63_ai_variant(port, (uint32_t)target);
    if (variant == (uint32_t)Z63_IPU_VARIANT_STOCK &&
        (mask & slot_bit((uint32_t)target)) == 0u)
        return (int)first;
    FxResult applied = apply_variant(port, (uint32_t)target, variant);
    return (int)(applied != FX_OK ? applied : first);
}

int fx_z63_ai_select_variant(FxZ63PortState *port, uint32_t slot,
                             uint32_t variant)
{
    if (!port || slot >= Z63_IPU_SLOT_COUNT ||
        !z63_ipu_variant_valid((z63_ipu_slot_t)slot,
                               (z63_ipu_variant_t)variant))
        return FX_ARGUMENT;
    if (!fx_z63_ai_allowed(port)) {
        fx_z63_ai_reset(port);
        return fx_z63_ai_restore_all(port);
    }
    int target = fx_z63_ai_subject_slot(fx_z63_ai_subject(port));
    if (target != (int)slot) {
        atomic_store_explicit(&port->ai.variants[slot], variant,
                              memory_order_release);
        if (atomic_load_explicit(&port->ai.active_mask,
                                 memory_order_acquire) & slot_bit(slot))
            return (int)restore_slot(port, slot);
        return FX_OK;
    }
    if (variant == (uint32_t)Z63_IPU_VARIANT_STOCK &&
        (atomic_load_explicit(&port->ai.active_mask,
                              memory_order_acquire) & slot_bit(slot)) == 0u) {
        atomic_store_explicit(&port->ai.variants[slot], variant,
                              memory_order_release);
        return FX_OK;
    }
    return (int)apply_variant(port, slot, variant);
}
