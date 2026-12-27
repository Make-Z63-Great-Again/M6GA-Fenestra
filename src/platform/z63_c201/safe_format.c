/* C2.01 CardService dispatch, before FileService unmounts the volume. */
#include "fenestra_safe_format.h"
#include "card_port_generated_data.h"
#include "../common/port_media.h"

extern int fx_port_safe_format_enabled(void);
extern int fx_z63_app_ready(void);

typedef uint64_t (*FormatFn)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
typedef uint64_t (*EraseFn)(uint32_t, uint32_t *);
typedef uint32_t (*MountFn)(const char *, void *, const uint64_t *);
typedef uint32_t (*UnmountFn)(const char *);

static const char *const drives[] = {"A:", "B:"};
static const char *const folders[] = {"A:\\FENESTRA", "B:\\FENESTRA"};
static const char *const media_dirs[][2] = {{"A:\\DCIM", "A:\\MISC"}, {"B:\\DCIM", "B:\\MISC"}};

static uint32_t unmount(const char *drive) {
    return ((UnmountFn)(uintptr_t)FX_PORT_SF_UNMOUNT)(drive);
}

/* Use the same volume, private media copy and one partition retry as CardService. */
static uint32_t mount_slot(uint32_t slot) {
    const char *drive = drives[slot];
    uint8_t *volume = ((uint8_t *const *)(uintptr_t)FX_PORT_SF_VOLUME)[slot];
    const uint64_t *media = ((const uint64_t *const *)(uintptr_t)FX_PORT_SF_MEDIA)[slot];
    if (!volume || !media) return FX_SAFE_FORMAT_ERROR;
    uint64_t copy[3] = {media[0], media[1], media[2]};
    MountFn mount = (MountFn)(uintptr_t)FX_PORT_SF_MOUNT;
    (void)unmount(drive);
    if (fx_card_port_stopping()) return FX_SAFE_FORMAT_ERROR;
    uint32_t status = mount(drive, volume, copy);
    if (status) (void)unmount(drive);
    if (status == UINT32_C(0x80001006) && !fx_card_port_stopping()) {
        volume[0x15] = 0x0bu;
        status = mount(drive, volume, copy);
        if (status) (void)unmount(drive);
    }
    return status;
}

/* The shared cleaner batches names. Recheck before each operation, including retries. */
#define SF_GUARD(name, address, args, call) \
    static uint32_t name args { \
        if (fx_card_port_stopping()) return FX_SAFE_FORMAT_ERROR; \
        return ((uint32_t (*) args)(uintptr_t)(address)) call; \
    }
SF_GUARD(sf_open, FX_PORT_SF_DIR_OPEN, (const char *p, int32_t *fd), (p, fd))
SF_GUARD(sf_next, FX_PORT_SF_DIR_NEXT, (int32_t fd, void *e), (fd, e))
SF_GUARD(sf_unlink, FX_PORT_SF_UNLINK, (const char *p), (p))
SF_GUARD(sf_rmdir, FX_PORT_SF_RMDIR, (const char *p), (p))
SF_GUARD(sf_mkdir, FX_PORT_SF_MKDIR, (const char *p), (p))
SF_GUARD(sf_setattr, FX_PORT_SF_SETATTR, (const char *p, uint32_t a), (p, a))
#undef SF_GUARD

/* Probe only for the full-erase step. An ambiguous result must never authorize erase. */
static uint32_t clean_slot(uint32_t slot, int probe_only, int *pass) {
    const char *drive = drives[slot];
    uint32_t status = mount_slot(slot);
    if (status) return status;
    int stock = 0;
    if (fx_card_port_stopping()) status = FX_SAFE_FORMAT_ERROR;
    else if (probe_only) {
        int32_t fd = -1;
        status = sf_open(folders[slot], &fd);
        stock = status == FX_SAFE_FORMAT_MISSING;
        if (!status && fd >= 0) (void)((uint32_t (*)(int32_t))(uintptr_t)FX_PORT_SF_DIR_CLOSE)(fd);
    } else {
        /* Stock file calls are slot-specific. Port file APIs redirect to the boot drive. */
        FxSafeFormatIO io = {
            .allocate = (void *(*)(uint32_t, uint32_t))(uintptr_t)FX_PORT_SF_ALLOC,
            .release = (void (*)(void *))(uintptr_t)FX_PORT_SF_RELEASE,
            .dir_open = sf_open, .dir_next = sf_next,
            .dir_close = (uint32_t (*)(int32_t))(uintptr_t)FX_PORT_SF_DIR_CLOSE,
            .unlink = sf_unlink, .rmdir = sf_rmdir, .mkdir = sf_mkdir, .setattr = sf_setattr,
            .media_dirs = media_dirs[slot], .media_dir_count = 2u, .boot_drive = drive[0],
        };
        stock = !fx_safe_format_handle(&io, drive, &status);
    }
    /* On success CardService performs the final mount and sends its notifications. */
    if (unmount(drive) || fx_card_port_stopping()) return FX_SAFE_FORMAT_ERROR;
    *pass = stock;
    return status;
}

static uint32_t protect(uint32_t slot, int probe_only, int *pass) {
    int boot = drives[slot][0] == fx_port_media_drive;
    if (boot) atomic_store(&fx_port_format_state, FX_PORT_FORMAT_ACTIVE);
    uint32_t status = clean_slot(slot, probe_only, pass);
    if (boot) atomic_store(&fx_port_format_state, *pass ? 0u : FX_PORT_FORMAT_SETTLE);
    return status;
}

uint64_t fx_z63_safe_format_erase_gate(uint32_t slot, uint32_t *card_state) {
    if (slot >= 2u || !fx_z63_app_ready() || fx_card_port_stopping()) return 0;
    if (fx_port_safe_format_enabled()) {
        int pass = 0;
        (void)protect(slot, 1, &pass);
        if (!pass) return 0;
    }
    return ((EraseFn)(uintptr_t)FX_PORT_SF_ERASE)(slot, card_state);
}

static uint64_t format_slot(uint32_t slot, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    const char *drive = (const char *)(uintptr_t)a0;
    if (!fx_z63_app_ready() || fx_card_port_stopping() || !drive || drive[0] != drives[slot][0] ||
        drive[1] != ':' || drive[2]) return FX_SAFE_FORMAT_ERROR;
    if (fx_port_safe_format_enabled()) {
        int pass = 0;
        uint32_t status = protect(slot, 0, &pass);
        if (!pass) return status;
    }
    FormatFn stock = (FormatFn)(uintptr_t)(slot ? FX_PORT_SF_STOCK_B : FX_PORT_SF_STOCK_A);
    return stock(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_safe_format_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return format_slot(0, a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_safe_format_sd_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return format_slot(1, a0, a1, a2, a3, a4, a5, a6, a7);
}
