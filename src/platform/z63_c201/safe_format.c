#include "safe_format.h"
#include "port_drive.h"
#include "port.h"
#include "item51.h"
#include "z63_feature_catalog.h"
#include "fenestra_safe_format.h"
#include "fenestra_gate.h"
#include "../../card_boot_native.h"

extern int fx_card_port_card_mounted(void);
extern int fx_card_port_boot_aborted(void);
extern uint64_t fx_z63_safe_format_stock(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint32_t fx_z63_journal_native_remove(const char *);
extern uint32_t fx_z63_card_mkdir(const char *);
extern uint32_t fx_z63_directory_open(const char *, int32_t *);
extern uint32_t fx_z63_directory_next(int32_t, void *);
extern uint32_t fx_z63_directory_close(int32_t);
extern uint32_t fx_z63_safe_format_rmdir(const char *);
extern uint32_t fx_z63_safe_format_setattr(const char *, uint32_t);

static void *sf_alloc(uint32_t bytes, uint32_t flags)
{
    (void)flags;
    return fx_card_boot_allocate(0, bytes);
}

static void sf_release(void *memory)
{
    fx_card_boot_release(0, memory);
}

static const char *const k_media_dirs[] = {"A:\\DCIM", "A:\\MISC"};

static int sf_enabled(void)
{
    FxZ63PortState *port = fx_z63_port_state();
    return port && fx_z63_item51_master(&port->item51) &&
           fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_SAFE_FORMAT);
}

static const FxSafeFormatIO k_io = {
    .enabled = sf_enabled,
    .allocate = sf_alloc,
    .release = sf_release,
    .dir_open = (uint32_t (*)(const char *, int32_t *))fx_z63_directory_open,
    .dir_next = fx_z63_directory_next,
    .dir_close = fx_z63_directory_close,
    .unlink = fx_z63_journal_native_remove,
    .rmdir = fx_z63_safe_format_rmdir,
    .mkdir = fx_z63_card_mkdir,
    .setattr = fx_z63_safe_format_setattr,
    .media_dirs = k_media_dirs,
    .media_dir_count = 2u,
    .boot_drive = 'A',
};

int fx_z63_safe_format_is_slot0(uint64_t context)
{
    for (uint32_t slot = 0u; slot < 2u; ++slot) {
        const uintptr_t *row = (const uintptr_t *)fx_z63_safe_format_slot_rows[slot];
        if (row && (uint64_t)row[1] == context)
            return slot == 0u;
    }
    return 0;
}

/* Returns 1 when stock format must still run, 0 when it must not. */
static int run_safe_format(FxZ63PortState *port, uint32_t *status_out)
{
    uint32_t status = 0u;
    atomic_fetch_add_explicit(&port->safe_format.hits, 1u, memory_order_relaxed);
    if (!fx_card_port_card_mounted() || fx_card_port_boot_aborted()) {
        status = FX_SAFE_FORMAT_ERROR;
        atomic_store_explicit(&port->safe_format.last_status, status, memory_order_relaxed);
        atomic_fetch_add_explicit(&port->safe_format.errors, 1u, memory_order_relaxed);
        *status_out = status;
        return 0;
    }
    if (fx_safe_format_handle(&k_io, "A:", &status) == 0) {
        atomic_fetch_add_explicit(&port->safe_format.passes, 1u, memory_order_relaxed);
        return 1;
    }
    atomic_store_explicit(&port->safe_format.last_status, status, memory_order_relaxed);
    if (status == 0u)
        atomic_fetch_add_explicit(&port->safe_format.intercepts, 1u, memory_order_relaxed);
    else
        atomic_fetch_add_explicit(&port->safe_format.errors, 1u, memory_order_relaxed);
    *status_out = status;
    return 0;
}

uint64_t fx_z63_safe_format_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    FxZ63PortState *port = fx_z63_port_state();
    /* The keep-FENESTRA format only knows drive A. */
    if (z63_port_drive() != 'A' || !port || !sf_enabled() || !fx_z63_safe_format_is_slot0(a0))
        return fx_z63_safe_format_stock(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t status = 0u;
    if (!run_safe_format(port, &status))
        return (uint64_t)status;
    return fx_z63_safe_format_stock(a0, a1, a2, a3, a4, a5, a6, a7);
}
