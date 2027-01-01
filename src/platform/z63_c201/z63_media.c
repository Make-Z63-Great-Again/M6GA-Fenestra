#include "../common/port_media.h"
#include "z63_c201_addrs.h"

/* FileService serializes this request. Its result at +0x110 belongs to w0's
 * drive, whereas the translated error word can still belong to the other card. */
uint64_t fx_z63_media_error_gate(uint64_t drive) {
    const uint32_t result = *(const volatile uint32_t *)(uintptr_t)Z63_C201_FILE_RESULT;
    const char boot = fx_port_media_drive;
    if ((result & ~1u) == UINT32_C(0x80005010) || result == -0x332u || result == -0x333u) {
        uint64_t letter = drive == 'a' || drive == 'b' ? drive - ('a' - 'A') : drive;
        if (letter == 'A' || letter == 'B') {
            atomic_fetch_add(&fx_port_media_epoch[letter - 'A'], 1u);
            if (letter == (uint32_t)boot)
                atomic_store_explicit(&fx_port_media_lost, 1u, memory_order_release);
        }
    }
    return ((uint64_t (*)(uint64_t))(uintptr_t)Z63_C201_FILE_TRANSLATE)(drive);
}

#ifdef FX_CARD_PORT_INPUTS
#include "z63_features.h"
#include "z63_boot_parent.h"

static _Atomic uintptr_t scan_stack;

/* Only this call site in the stock parent loop can borrow a sector. The
 * directory parser's nested lookups continue to use stock-owned buffers. */
uint32_t fx_z63_root_view_gate(uint32_t volume, uint64_t sector, const uint8_t **out) {
    typedef uint32_t (*GetSector)(uint32_t, uint64_t, const uint8_t **);
    uintptr_t stack = atomic_load_explicit(&scan_stack, memory_order_acquire);
    if (volume <= 1u && fx_boot_loader_stack(stack, (uintptr_t)out) &&
        fx_boot_loader_stack(stack, (uintptr_t)&stack)) {
        FxPortState *s = fx_port_published_state();
        FxZ63FeatureState *fs = fx_z63_fs(s);
        if (fs && fs->boot_log.root_scan.volume == volume) {
            if (fx_port_media_removed() || fx_startup_service_shutting_down(fx_port_core_startup(s)))
                return UINT32_C(0x80005011);
            const uint8_t *view = fx_z63_scan_view(&fs->boot_log.root_scan, sector);
            if (view) { *out = view; return 0u; }
        }
    }
    return ((GetSector)(uintptr_t)Z63_C201_FS_GET_SECTOR)(volume, sector, out);
}

/* This call site fills one stock cache line. Scope read-ahead to the synchronous
 * parent lookup on the loader stack, under the original filesystem lock. */
uint32_t fx_z63_root_sector_gate(uint32_t volume, uint64_t sector, uint32_t count, void *dst) {
    FxZ63SectorRead read_sectors = (FxZ63SectorRead)(uintptr_t)Z63_C201_FS_READ_SECTORS;
    uintptr_t stack = atomic_load_explicit(&scan_stack, memory_order_acquire);
    if (!fx_boot_loader_stack(stack, (uintptr_t)&stack) || volume > 1u || count != 1u || !dst)
        return read_sectors(volume, sector, count, dst);
    FxPortState *s = fx_port_published_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || fs->boot_log.root_scan.volume != volume) return read_sectors(volume, sector, count, dst);
    if (fx_port_media_removed() || fx_startup_service_shutting_down(fx_port_core_startup(s)))
        return UINT32_C(0x80005011);
    const volatile uint8_t *v = (const volatile uint8_t *)(uintptr_t)Z63_C201_FS_VOLUME_TABLE + volume * 0xe0u;
    uint16_t shift = *(const volatile uint16_t *)(v + 0x3e);
    uint32_t spc = *(const volatile uint32_t *)(v + 0x80);
    if (v[0x3c] != 9u || *(const volatile uint16_t *)(v + 0x74) != 512u ||
        shift < 9u || shift > 25u || spc != (1u << (shift - 9u)))
        return read_sectors(volume, sector, count, dst);
    return fx_z63_scan_sector(&fs->boot_log.root_scan, read_sectors, sector, dst,
        *(const volatile uint64_t *)(v + 0xa0), *(const volatile uint64_t *)(v + 0x90), spc);
}

/* The stock filesystem lock serializes parent resolution. Never call a file API here. */
uint32_t fx_z63_boot_parent_gate(uint32_t volume, const char *name, uint32_t attr,
                                 uint32_t create, void *file, uint64_t *cluster, uint64_t *cursor) {
    static _Atomic uint32_t sequence;
    FxZ63ParentLookup lookup = (FxZ63ParentLookup)(uintptr_t)Z63_C201_EXFAT_PARENT;
    if (name && fx_z63_parent_name(name) && !fx_port_media_removed()) {
        uint32_t serial = atomic_fetch_add_explicit(&sequence, 1u, memory_order_relaxed) + 1u;
        FxPortState *s = fx_port_published_state();
        if (s && fx_boot_loader_stack((uintptr_t)atomic_load(&s->task_stack), (uintptr_t)cluster) &&
            !fx_startup_service_shutting_down(fx_port_core_startup(s))) {
            FxZ63FeatureState *fs = fx_z63_fs(s);
            int gate = fs && s->boot_timing.parent.request == FX_PARENT_GATE && volume <= 1u &&
                attr == 16u && !create && !file && cursor == cluster + 1;
            uint64_t start = fx_load_ticks_now();
            if (gate) {
                fs->boot_log.root_scan.volume = volume;
                atomic_store_explicit(&scan_stack, (uintptr_t)atomic_load(&s->task_stack), memory_order_release);
            }
            uint32_t rc = fx_z63_resolve_parent(&s->boot_timing.parent, serial, start, fx_load_frq_hz(),
                                                lookup, volume, name, attr, create, file, cluster, cursor);
            if (gate) {
                atomic_store_explicit(&scan_stack, 0u, memory_order_release);
                fs->boot_log.root_scan.count = 0u;
                fs->boot_log.root_scan.ticks += fx_load_ticks_now() - start;
            }
            return rc;
        }
    }
    return lookup(volume, name, attr, create, file, cluster, cursor);
}
#endif
