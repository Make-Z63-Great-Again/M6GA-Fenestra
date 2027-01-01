#ifndef Z63_COLOR_ROW_WINDOW_H
#define Z63_COLOR_ROW_WINDOW_H

/* RGB and NLG are rebuilt before PREPARE, while the shooting screen is
 * hidden. Carry recent evidence only across these exact stock copies.
 * Never extend this window on a copy, menu poll, or unknown view. */
static _Atomic uint64_t s_movie_seen;
static _Atomic uint64_t s_curve_armed;

void vc_i_arm_rows(uint32_t type)
{
    const volatile uint8_t *mode = fw_view(Z63_GRID_MODE_ADDR, 1u);
    const uint64_t now = type && mode && *mode == 1u ? fw_ticks() : 0u;
    atomic_store_explicit(&s_curve_armed, now, memory_order_release);
    if (!type) atomic_store_explicit(&s_movie_seen, 0u, memory_order_release);
}

static unsigned vc_format_error(uint32_t file_type)
{
    uint32_t current, tone;
    if (!video_feature_on(Z63_FEATURE_VIDEO_COLOR_LUT)) return 6u;
    if (fx_z63_tone_state(FX_Z63_TONE_KEY_FILE_TYPE, &current, 0) != FX_OK) return 7u;
    if (current != file_type) return 8u;
    if (fx_z63_tone_state(vc_log_tone_key(current), &tone, 0) != FX_OK) return 9u;
    return tone == FX_Z63_VIDEO_COLOR_TONE_LOG ? 0u : 10u;
}

static int log_format_selected(uint32_t file_type)
{
    return !vc_format_error(file_type);
}

int vc_i_table_context(uint32_t file_type)
{
    if (!log_format_selected(file_type)) return 0;
    return vc_i_movie_context() ? 1 : (int)vc_i_movie_rebuild();
}

int vc_i_log_format_active(uint32_t file_type)
{
    if (!log_format_selected(file_type)) {
        CO_SET(CO_MODE, 65536u | file_type);
        return 0;
    }
    if (!vc_i_movie_context()) return 0;
    if (file_type == FX_Z63_VIDEO_COLOR_FILE_H265_10 && fx_z63_live_view() == Z63_VIEW_VIDEO)
        atomic_store_explicit(&s_movie_seen, fw_ticks(), memory_order_release);
    return 1;
}

/* 1..5 grant a row, 6..15 explain why it was declined. */
unsigned vc_i_row_decision(void)
{
    unsigned error = vc_format_error(FX_Z63_VIDEO_COLOR_FILE_H265_10);
    if (error) return error;
    if (vc_i_movie_context()) return 1u;
    const volatile uint8_t *mode = fw_view(Z63_GRID_MODE_ADDR, 1u);
    if (!mode || *mode > 1u) return 11u;
    if (*mode != 1u || fx_z63_live_view() == Z63_VIEW_PHOTO) {
        atomic_store_explicit(&s_movie_seen, 0u, memory_order_release);
        atomic_store_explicit(&s_curve_armed, 0u, memory_order_release);
        return 12u;
    }
    const uint32_t rebuild = vc_i_movie_rebuild();
    if (rebuild) return rebuild;
    const uint64_t live = atomic_load_explicit(&s_movie_seen, memory_order_acquire);
    const uint64_t armed = atomic_load_explicit(&s_curve_armed, memory_order_acquire);
    const uint64_t now = fw_ticks(), span = 2u * fw_rate();
    if (live && now - live < span) return 4u;
    if (armed && now - armed < span) return 5u;
    return 13u;
}
#endif
