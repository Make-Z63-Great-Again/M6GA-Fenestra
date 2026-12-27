#include "fenestra_core_port.h"
#include "fenestra_core_runtime.h"
#include "fenestra_nvm_guard.h"
#include "fenestra_nvm_virtual.h"
#include "native_translation_impl.h"
#include "card_port_generated_data.h"
#ifdef FX_Z63_SHUTDOWN_CLEANUP
#include "port_state.h"
#include "port_nvm_dir.h"
#endif
#ifndef FX_PORT_BOOT_DRIVE
#define FX_PORT_BOOT_DRIVE FX_PORT_NVM_BOOT_DRIVE
#endif
#include "fenestra_port_card_shim.h"
#include "port_card_dma.h"

static const uint64_t fx_port_nvm_guard_masks[] = FX_PORT_NVM_MASKS;

static const FxNvmGuard fx_port_nvm_guard = {
    .active = fx_port_nvm_guard_active,
    .masks = fx_port_nvm_guard_masks,
    .mask_words = (uint32_t)(sizeof(fx_port_nvm_guard_masks) / sizeof(fx_port_nvm_guard_masks[0])),
    .fail_closed_above = 0u,
};

static const FxNvmReplaySpec fx_port_nvm_replay_specs[] = FX_PORT_NVM_REPLAY_SPECS;

static FxNvmVirtualStore *port_nvm_store(void) { return fx_core_nvm_store(); }

static uint64_t fx_port_nvm_now_ms(void) {
    uint64_t ticks = 0u, freq = 0u;
    __asm__ volatile("isb; mrs %0, cntpct_el0; mrs %1, cntfrq_el0" : "=&r"(ticks), "=r"(freq));
    if (!freq || freq > UINT64_MAX / 1000u) return 0u;
    return (ticks / freq) * 1000u + ((ticks % freq) * 1000u) / freq;
}

static int fx_port_nvm_ram_writable(uintptr_t addr, uint32_t bytes) {
    if (!addr || !bytes || addr > UINTPTR_MAX - bytes) return 0;
    for (uint64_t at = (uint64_t)addr; at < (uint64_t)addr + bytes; ) {
        uint64_t par = fx_translation_probe((uintptr_t)at, FX_TRANSLATE_EL1_WRITE);
        uint64_t pa = par & UINT64_C(0x0000fffffffff000);
        if ((par & 1u) || pa < FX_PORT_NVM_RAM_LO || pa >= FX_PORT_NVM_RAM_HI) return 0;
        uint64_t step = 4096u - (at & 4095u);
        if (step > ((uint64_t)addr + bytes) - at) step = ((uint64_t)addr + bytes) - at;
        at += step;
    }
    return 1;
}

static uint32_t fx_port_nvm_read_synced(int32_t fd, void *dst, uint32_t bytes, uint32_t *done) {
    return fx_port_card_read_bounced((FxPortRawCardReadFn)(uintptr_t)FX_PORT_NVM_READ, fd, dst, bytes, done);
}

/* A replay/flush already in progress may span several firmware calls. */
static int32_t shadow_open(const char *p, uint32_t flags, uint32_t attr) {
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && defined(FX_CARD_PORT_INPUTS)
    FxBootParent *parent = !flags && !attr ? fx_port_boot_parent(fx_port_published_state(), FX_PARENT_REPLAY) : 0;
#endif
    int32_t fd = fx_port_media_removed() ? -1 :
        ((int32_t (*)(const char *, uint32_t, uint32_t))(uintptr_t)FX_PORT_NVM_OPEN)(p, flags, attr);
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && defined(FX_CARD_PORT_INPUTS)
    fx_boot_parent_end(parent);
    if (parent && fd < 0 && (uint32_t)fd != UINT32_C(0x80000010)) parent->cluster = 0u;
#endif
    return fd;
}
static uint32_t shadow_write(int32_t fd, const void *p, uint32_t n, uint32_t *done, void *ctx) {
    if (fx_port_media_removed()) { *done = 0u; return 1u; }
    return ((uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))
            (uintptr_t)FX_PORT_NVM_WRITE)(fd, p, n, done, ctx);
}
static uint32_t shadow_close(int32_t fd) {
    return fx_port_media_removed() ? 1u : ((uint32_t (*)(int32_t))(uintptr_t)FX_PORT_NVM_CLOSE)(fd);
}
static uint32_t shadow_unlink(const char *p) {
    return fx_port_media_removed() ? 1u : ((uint32_t (*)(const char *))(uintptr_t)FX_PORT_NVM_UNLINK)(p);
}
static uint32_t shadow_mkdir(const char *p) {
    return fx_port_media_removed() ? 1u : ((uint32_t (*)(const char *))(uintptr_t)FX_PORT_NVM_MKDIR)(p);
}

static const FxNvmVirtualIO fx_port_nvm_io = {
    .allocate = (void *(*)(uint32_t, uint32_t))(uintptr_t)FX_PORT_NVM_ALLOC,
    .release = (void (*)(void *))(uintptr_t)FX_PORT_NVM_RELEASE,
    .open = shadow_open,
    .read = fx_port_nvm_read_synced,
    .write = shadow_write,
    .close = shadow_close,
    .unlink = FX_PORT_NVM_UNLINK ? shadow_unlink : 0,
    .mkdir = FX_PORT_NVM_MKDIR ? shadow_mkdir : 0,
    .now_ms = fx_port_nvm_now_ms,
    .ram_writable = fx_port_nvm_ram_writable,
    .drive = FX_PORT_NVM_BOOT_DRIVE,
    .tag6 = FX_PORT_NVM_TAG6,
    .target_sha256 = FX_PORT_NVM_TARGET_SHA,
};

int fx_card_port_nvm_on_latch(void) {
    FxNvmVirtualStore *store = port_nvm_store();
    if (!store) return (int)FX_STATE;
    uint32_t spec_n = (uint32_t)(sizeof(fx_port_nvm_replay_specs) / sizeof(fx_port_nvm_replay_specs[0]));
    FxNvmVirtualIO io = fx_port_nvm_io;
    io.drive = fx_port_active_drive();
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    FxPortState *state = fx_port_state();
    FxBootParent *parent = fx_port_boot_parent(state, FX_PARENT_NVM);
    uint64_t scan_start = fx_load_ticks_now();
    FxResult scan = fx_port_shadow_dir(io.drive, io.tag6, state ? &state->boot_timing.nvm_open : 0);
    fx_boot_parent_end(parent);
    if (state) state->boot_timing.nvm_scan_ticks += fx_load_ticks_now() - scan_start;
    if (scan == FX_CLOSE || scan == FX_INTERRUPTED) return (int)scan;
    if (scan == FX_EMPTY) {
        spec_n = 0u;
        io.mkdir = 0; /* The directory already exists. Real flush failures still set card_healthy. */
    }
    if (state) state->replay_pairs = spec_n;
    /* Start fresh after directory preparation. Only the synchronous A/B reads opt in. */
    if (parent) {
        parent->replay_opens = 0u;
        parent->replay_limit = 2u * spec_n;
    }
#endif
    FxResult r = fx_nvm_virtual_activate(store, &io, fx_port_nvm_replay_specs, spec_n);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    if (parent) {
        parent->replay_limit = 0u;
        parent->cluster = 0u;
    }
#endif
    int32_t (*delay_fn)(uint32_t) = (int32_t (*)(uint32_t))(uintptr_t)FX_PORT_NVM_TASK_DELAY;
    for (uint32_t wait = 0u; r == FX_BUSY && wait < 5000u; ++wait) {
#ifdef FX_Z63_SHUTDOWN_CLEANUP
        if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
#endif
        (void)delay_fn(1u);
        r = fx_nvm_virtual_activate(store, &io, fx_port_nvm_replay_specs, spec_n);
    }
    return (int)r;
}

int fx_card_port_nvm_poll(uint64_t now_ms, int force_all) {
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    if (fx_port_media_removed() || (force_all && !fx_card_port_card_mounted())) return FX_INTERRUPTED;
#endif
    FxNvmVirtualStore *store = port_nvm_store();
    if (!store) return (int)FX_STATE;
    if (!now_ms && !force_all) now_ms = fx_port_nvm_now_ms();
    return (int)fx_nvm_virtual_poll_flush(store, now_ms, force_all);
}

int fx_card_port_nvm_clear(void) {
    FxNvmVirtualStore *store = port_nvm_store();
    if (!store) return (int)FX_STATE;
    return (int)fx_nvm_virtual_clear(store,
        fx_port_nvm_replay_specs, (uint32_t)(sizeof(fx_port_nvm_replay_specs) / sizeof(fx_port_nvm_replay_specs[0])));
}

uint32_t fx_card_port_nvm_status(int clearing) {
    FxNvmVirtualStore *store = port_nvm_store();
    if (!store) return FX_NVM_STATUS_NORMAL;
    return fx_nvm_virtual_status(store, fx_port_nvm_guard_active(), clearing);
}

int fx_card_port_nvm_should_block(uint32_t block_id) {
    return fx_nvm_guard_should_block(&fx_port_nvm_guard, block_id);
}

int fx_card_port_nvm_write_schema(uint32_t block_id, const void *desc) {
    if (!fx_nvm_guard_should_block(&fx_port_nvm_guard, block_id)) return 0;
    FxNvmVirtualStore *store = port_nvm_store();
    if (store && desc) {
        const void *buf = *(const void *const *)desc;
        uint32_t bytes = *(const uint32_t *)((const uint8_t *)desc + 8u);
        (void)fx_nvm_virtual_write(store, block_id, buf, bytes);
    }
    return 1;
}

int fx_card_port_nvm_write_block(uint32_t block_id, const void *buf, uint32_t bytes) {
    if (!fx_nvm_guard_should_block(&fx_port_nvm_guard, block_id)) return 0;
    FxNvmVirtualStore *store = port_nvm_store();
    if (store) (void)fx_nvm_virtual_write(store, block_id, buf, bytes);
    return 1;
}

int fx_card_port_nvm_erase_block(uint32_t block_id) {
    if (!fx_nvm_guard_should_block(&fx_port_nvm_guard, block_id)) return 0;
    FxNvmVirtualStore *store = port_nvm_store();
    if (store) (void)fx_nvm_virtual_erase(store, block_id);
    return 1;
}

int fx_card_port_nvm_read_pre(uint32_t block_id) {
    if (!fx_nvm_guard_should_block(&fx_port_nvm_guard, block_id)) return 0;
    FxNvmVirtualStore *store = port_nvm_store();
    return store ? fx_nvm_virtual_is_erased(store, block_id) : 0;
}

uint32_t fx_card_port_nvm_read_schema_post(uint32_t block_id, void *desc, uint32_t orig_res) {
    if (!fx_nvm_guard_should_block(&fx_port_nvm_guard, block_id) || !desc) return orig_res;
    FxNvmVirtualStore *store = port_nvm_store();
    if (!store) return orig_res;
    void *buf = *(void *const *)desc;
    uint32_t bytes = *(const uint32_t *)((const uint8_t *)desc + 8u);
    return fx_nvm_virtual_read(store, block_id, buf, bytes) ? 1u : orig_res;
}

uint32_t fx_card_port_nvm_read_block_post(uint32_t block_id, void *buf, uint32_t bytes, uint32_t orig_res) {
    if (!fx_nvm_guard_should_block(&fx_port_nvm_guard, block_id) || !buf) return orig_res;
    FxNvmVirtualStore *store = port_nvm_store();
    if (!store) return orig_res;
    return fx_nvm_virtual_read(store, block_id, buf, bytes) ? 1u : orig_res;
}
