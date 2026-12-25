#include "safe_format.h"
#include "port.h"
#include "item51.h"
#include "z63_feature_catalog.h"
#include "fenestra_safe_format.h"
#include "fenestra_gate.h"
#include "../../card_boot_native.h"

/* Not fx_card_port_boot_aborted: that is also set after a card that could not
 * be mounted was put in, and such a card must still be formattable. */
extern int fx_card_port_stopping(void);
extern uint64_t fx_z63_safe_format_stock(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_safe_format_sd_stock(uint64_t, uint64_t, uint64_t, uint64_t,
                                            uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_safe_format_erase_stock(uint32_t, uint32_t *);
/* The camera's own functions. The Port's wrappers send A:\FENESTRA to the drive
 * it was started from and refuse all I/O once that card is out; here each path
 * must reach the card being formatted. */
extern uint32_t fx_z63_stock_journal_native_remove(const char *);
extern uint32_t fx_z63_stock_card_mkdir(const char *);
extern uint32_t fx_z63_stock_directory_open(const char *, int32_t *);
extern uint32_t fx_z63_stock_directory_next(int32_t, void *);
extern uint32_t fx_z63_stock_directory_close(int32_t);
extern uint32_t fx_z63_safe_format_rmdir(const char *);
extern uint32_t fx_z63_safe_format_setattr(const char *, uint32_t);
extern uint32_t fx_z63_safe_format_mount(const char *, void *, const uint64_t *);
extern uint32_t fx_z63_safe_format_unmount(const char *);

static void *sf_alloc(uint32_t bytes, uint32_t flags)
{
    (void)flags;
    return fx_card_boot_allocate(0, bytes);
}

static void sf_release(void *memory)
{
    fx_card_boot_release(0, memory);
}

/* One row a slot: 0 = "A:" (CFexpress), 1 = "B:" (SD). */
static const char *const k_drives[2] = {"A:", "B:"};
static const char *const k_folders[2] = {"A:\\FENESTRA", "B:\\FENESTRA"};
static const char *const k_media_dirs[2][2] = {{"A:\\DCIM", "A:\\MISC"},
                                              {"B:\\DCIM", "B:\\MISC"}};

static int sf_enabled(void)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return 0;
    /* The switches have not been read yet, or GATE.CFG failed to decode: stay on. */
    if (!atomic_load_explicit(&port->fenestra_booted, memory_order_acquire) ||
        atomic_load_explicit(&port->gate_state_error, memory_order_acquire)) return 1;
    return fx_z63_item51_master(&port->item51) &&
           fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_SAFE_FORMAT);
}

#define SF_IO(slot, letter) { \
    .enabled = sf_enabled, \
    .allocate = sf_alloc, \
    .release = sf_release, \
    .dir_open = (uint32_t (*)(const char *, int32_t *))fx_z63_stock_directory_open, \
    .dir_next = fx_z63_stock_directory_next, \
    .dir_close = fx_z63_stock_directory_close, \
    .unlink = fx_z63_stock_journal_native_remove, \
    .rmdir = fx_z63_safe_format_rmdir, \
    .mkdir = fx_z63_stock_card_mkdir, \
    .setattr = fx_z63_safe_format_setattr, \
    .media_dirs = k_media_dirs[slot], \
    .media_dir_count = 2u, \
    .boot_drive = letter, \
}
static const FxSafeFormatIO k_io[2] = {SF_IO(0, 'A'), SF_IO(1, 'B')};

int fx_z63_safe_format_is_drive(uint64_t context, uint32_t slot)
{
    const char *drive = (const char *)(uintptr_t)context;
    return drive && slot < 2u && drive[0] == k_drives[slot][0] && drive[1] == ':' && !drive[2];
}

/* The file service unmounts the card inside its format request, so start from
 * the same state and mount again: same steps as the stock mount at 0x40327b14,
 * including its second try. */
static uint32_t sf_mount(uint32_t slot)
{
    const char *drive = k_drives[slot];
    uint8_t *volume = ((uint8_t *const *)fx_z63_safe_format_volume[0])[slot];
    const uint64_t *media = ((const uint64_t *const *)fx_z63_safe_format_volume[1])[slot];
    if (!volume || !media) return FX_SAFE_FORMAT_ERROR;
    uint64_t copy[3] = {media[0], media[1], media[2]};
    (void)fx_z63_safe_format_unmount(drive);
    uint32_t status = fx_z63_safe_format_mount(drive, volume, copy);
    if (status) (void)fx_z63_safe_format_unmount(drive);
    if (status == UINT32_C(0x80001006)) {
        volume[0x15] = 0x0bu;
        status = fx_z63_safe_format_mount(drive, volume, copy);
        if (status) (void)fx_z63_safe_format_unmount(drive);
    }
    return status;
}

/* The two mount results that say what is on the card: 0x80001006 = no usable
 * boot record, also after the second try; 0x80006003 = a partition type that is
 * neither FAT nor exFAT. Such a card has no FENESTRA folder to keep. The stock
 * code also reports a damaged exFAT header (0x80008002), a busy file system and
 * a full mount table as "unformatted"; none of them shows that the folder is
 * gone, so here they refuse. */
static int sf_unformatted(uint32_t status)
{
    return status == UINT32_C(0x80001006) || status == UINT32_C(0x80006003);
}

/* 1 when the card holds the FENESTRA folder or when that cannot be told. */
static int sf_must_keep(uint32_t slot)
{
    uint32_t status = fx_card_port_stopping() ? FX_SAFE_FORMAT_ERROR : sf_mount(slot);
    if (status) return !sf_unformatted(status);
    int32_t fd = -1;
    status = fx_z63_stock_directory_open(k_folders[slot], &fd);
    if (!status && fd >= 0) (void)fx_z63_stock_directory_close(fd);
    (void)fx_z63_safe_format_unmount(k_drives[slot]);
    return status != FX_SAFE_FORMAT_MISSING;
}

/* Returns 1 when stock format must still run, 0 when it must not. */
static int run_safe_format(FxZ63PortState *port, uint32_t slot, uint32_t *status_out)
{
    uint32_t status = 0u;
    atomic_fetch_add_explicit(&port->safe_format.hits, 1u, memory_order_relaxed);
    status = fx_card_port_stopping() ? FX_SAFE_FORMAT_ERROR : sf_mount(slot);
    if (sf_unformatted(status) && !fx_card_port_stopping()) {
        atomic_store_explicit(&port->safe_format.last_status, status, memory_order_relaxed);
        atomic_fetch_add_explicit(&port->safe_format.passes, 1u, memory_order_relaxed);
        return 1;
    }
    if (status) {
        atomic_store_explicit(&port->safe_format.last_status, status, memory_order_relaxed);
        atomic_fetch_add_explicit(&port->safe_format.errors, 1u, memory_order_relaxed);
        *status_out = status;
        return 0;
    }
    const int handled = fx_safe_format_handle(&k_io[slot], k_drives[slot], &status);
    /* Leave the card as the stock format does: CardService mounts it later. */
    (void)fx_z63_safe_format_unmount(k_drives[slot]);
    if (!handled) {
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

uint64_t fx_z63_safe_format_erase_gate(uint32_t slot, uint32_t *card_state)
{
    /* The stock caller does not read the result. */
    if (fx_z63_port_state() && sf_enabled() && (slot >= 2u || sf_must_keep(slot))) return 0u;
    return fx_z63_safe_format_erase_stock(slot, card_state);
}

/* Returns 1 when the stock format must run. */
static int sf_gate(uint32_t slot, uint64_t context, uint32_t *status)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !sf_enabled()) return 1;
    if (!fx_z63_safe_format_is_drive(context, slot)) {
        /* On, but which card this is cannot be told. */
        atomic_store_explicit(&port->safe_format.last_status, FX_SAFE_FORMAT_ERROR, memory_order_relaxed);
        atomic_fetch_add_explicit(&port->safe_format.errors, 1u, memory_order_relaxed);
        *status = FX_SAFE_FORMAT_ERROR;
        return 0;
    }
    return run_safe_format(port, slot, status);
}

uint64_t fx_z63_safe_format_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    uint32_t status = 0u;
    if (!sf_gate(0u, a0, &status)) return status;
    return fx_z63_safe_format_stock(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_safe_format_sd_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    uint32_t status = 0u;
    if (!sf_gate(1u, a0, &status)) return status;
    return fx_z63_safe_format_sd_stock(a0, a1, a2, a3, a4, a5, a6, a7);
}
