/* Private to z63_page_undo.c. The retained loader is the only resume owner. */
#ifndef FX_Z63_HOT_RESUME_H
#define FX_Z63_HOT_RESUME_H

extern FxResult fx_card_port_install(const FxCardPayloadBoot *boot);
extern int fx_z63_resume(void);

static int z63_system_quiet(void) {
    const uintptr_t base = Z63_C201_SYSC_STATE;
    if (z63_probe(base, FX_TRANSLATE_EL1_READ) & 1u) return 0;
    const volatile uint32_t *words = (const volatile uint32_t *)base;
    const volatile uint8_t *bytes = (const volatile uint8_t *)base;
    return words[0] == 1u && !words[0x18u / 4u] && !words[0x34u / 4u] &&
        !bytes[0x0du] && !bytes[0x0eu] && !bytes[0x15u];
}

/* No callback into the former Loader's stack. Its veneer island must still match. */
static FxResult z63_check_veneers(uint32_t offset, const void *expected, uint32_t bytes) {
    if (offset || !bytes || bytes != ROUTE_COUNT * 24u || !s_veneer_base) return FX_ARGUMENT;
    for (uint32_t i = 0u; i < bytes; i += FX_BOOT_PAGE)
        if (z63_probe(s_veneer_base + i, FX_TRANSLATE_EL1_READ) & 1u) return FX_CAPABILITY;
    if (z63_probe(s_veneer_base + bytes - 1u, FX_TRANSLATE_EL1_READ) & 1u) return FX_CAPABILITY;
    return memcmp((const void *)s_veneer_base, expected, bytes) ? FX_STALE : FX_OK;
}

static int z63_can_resume(uintptr_t alias) {
    return !fx_port_media_removed() && !k_undo.armed && fx_z63_app_ready() &&
        atomic_load(PHASE_R) == 3u && !(atomic_load(PHASE_R + 1) &
            (FX_BOOT_GATE_COMMITTING | FX_BOOT_GATE_COMMITTED | FX_BOOT_GATE_ROLLBACK_FAILED)) &&
        fx_card_boot_alias_live(FX_BOOT_CONTROL_ADDRESS, alias) && z63_system_quiet() &&
        fx_card_port_card_mounted();
}

int fx_z63_wait_resume(void) {
    uintptr_t alias = k_undo.ctrl_alias;
    if (!alias || k_undo.armed || !fx_z63_loader_exited() || !fx_z63_app_ready()) return 0;
    uint64_t start = fx_card_boot_clock_ms(0), last = start;
    unsigned stable = 0u;
    for (unsigned i = 0u; i < 1200u; ++i) {
        if (fx_card_boot_wait_ms(0, 50u) != FX_OK || fx_port_media_removed()) return 0;
        uint64_t now = fx_card_boot_clock_ms(0);
        if (now - last > 3000u || now - start >= 60000u) return 0;
        last = now;
        stable = z63_can_resume(alias) ? stable + 1u : 0u;
        if (stable != 3u) continue;
        FxCardPayloadBoot boot = {.bytes = sizeof(boot), .arena_address = s_veneer_base,
            .boot_drive = *(const volatile uint32_t *)(uintptr_t)FX_BOOT_DRIVE_ADDRESS & 255u,
            .alias_address = alias, .capacity = ROUTE_COUNT * 24u, .copy = z63_check_veneers};
        if (!fx_z63_resume() || !z63_can_resume(alias)) return 0;
        atomic_store((_Atomic uint32_t *)(alias + 64u), 0u);
        if (fx_card_port_install(&boot) != FX_OK) return 0;
        if (!z63_system_quiet() || fx_port_media_removed() ||
            (atomic_load(GATE_W(alias)) & FX_BOOT_GATE_ABORT)) {
            atomic_store((_Atomic uint32_t *)alias, 4u);
            fx_card_port_uninstall(1);
            return 0;
        }
        atomic_store_explicit((_Atomic uint32_t *)alias, 4u, memory_order_release);
        return 1;
    }
    return 0;
}
#endif
