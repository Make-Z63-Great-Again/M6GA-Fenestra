#ifndef Z63_COLOR_HUD_REFRESH_H
#define Z63_COLOR_HUD_REFRESH_H
/* Workers publish a generation only. The UI task owns the rebuild and
 * never keeps a native widget pointer across screens. */
static _Atomic uint32_t s_hud_ticket, s_hud_events;
static atomic_flag s_hud_busy = ATOMIC_FLAG_INIT;
static void hud_request(void)
{
    atomic_store_explicit(&s_hud_ticket, atomic_load(&s_generation), memory_order_release);
}

/* Called only from the native Log branch, not from generic PNG lookups. */
uint32_t fx_log_hud_fill(void)
{
    uint32_t fill = fx_log_fill();
    uint32_t event = atomic_fetch_add(&s_hud_events, 1u) + 1u;
    CO_SET(CO_HUD, (event << 16) | (fill ? fill : 0xa7cu));
    (void)event;
    return fill;
}

static int hud_ready(void)
{
    return fx_z63_app_ready() && !fx_z63_recording_phase() &&
           fx_z63_live_view() == Z63_VIEW_VIDEO &&
           FW_AT(uint64_t, Z63_VC_HUD_INDEX_SLOT) == Z63_VC_HUD_INDEX_READY &&
           FW_AT(uint64_t, Z63_VC_HUD_REFRESH_SLOT) == Z63_VC_HUD_REFRESH_FN &&
           FW_AT(uint32_t, Z63_VC_HUD_REFRESH_FN) == Z63_VC_HUD_REFRESH_FIRST &&
           FW_AT(uint32_t, Z63_VC_HUD_REFRESH_LAST) == Z63_VC_HUD_REFRESH_TAIL &&
           fw_route(Z63_VC_HUD_LV_SITE, Z63_VC_HUD_LV_STOCK) == FW_ROUTE_READY &&
           vc_i_log_format_active(FX_Z63_VIDEO_COLOR_FILE_H265_10);
}

void fx_z63_log_hud_poll(void)
{
    static uint32_t seen, attempts;
    static uint64_t start;
    uint32_t ticket = atomic_load_explicit(&s_hud_ticket, memory_order_acquire);
    if (!ticket || atomic_flag_test_and_set_explicit(&s_hud_busy, memory_order_acquire)) return;
    uint64_t now = fw_ticks();
    if (seen != ticket) {
        seen = ticket;
        attempts = 0;
        start = now;
    }
    /* Allow startup to finish. A second pass covers a late panel switch. */
    if (now - start < (attempts ? 2u * fw_rate() : fw_rate() / 4u)) goto out;
    if (now - start >= 15u * fw_rate()) goto retire;
    if (!hud_ready()) goto out;
    uint32_t selected = atomic_load_explicit(&s_display_state, memory_order_acquire) >> 1;
    if (selected != fx_z63_log_pipeline_active_type() ||
        ticket != atomic_load(&s_generation) || fx_z63_recording_phase()) goto out;
#if defined(FX_FREESTANDING) && defined(__aarch64__)
    ((void (*)(void))(uintptr_t)Z63_VC_HUD_REFRESH_FN)();
#else
    extern void fx_test_hud_rebuild(void);
    fx_test_hud_rebuild();
#endif
    if (++attempts < 2u) goto out;
retire:
    (void)atomic_compare_exchange_strong(&s_hud_ticket, &ticket, 0u);
out:
    atomic_flag_clear_explicit(&s_hud_busy, memory_order_release);
}
#endif
