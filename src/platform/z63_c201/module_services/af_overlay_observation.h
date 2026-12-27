/* Private to af_overlay.c: uses its AF state, stock accessors and rollback helpers. */
#ifndef FX_Z63_AF_OVERLAY_OBSERVATION_H
#define FX_Z63_AF_OVERLAY_OBSERVATION_H

static int af_word_is(uint64_t at, uint32_t word)
{
    const volatile uint8_t *p = fw_view(at, sizeof(word));
    return p && *(const volatile uint32_t *)(const volatile void *)p == word;
}

static int af_settings_ready(void)
{
    return af_word_is(Z63_AF_OVL_STOCK_SETTING_GET, Z63_AF_OVL_SETTING_WORD);
}

static void af_context_update(uint32_t focus, uint32_t area, uint32_t subject)
{
    if (focus == s_af.focus_mode && area == s_af.af_area && subject == s_af.subject) return;
    s_af.focus_mode = focus;
    s_af.af_area = area;
    s_af.subject = subject;
    atomic_fetch_add_explicit(&s_af.observation_generation, 1u, memory_order_acq_rel);
}

static FxResult af_op_status(FxServiceReply *a)
{
    FxZ63AfStatus s;
    memset(&s, 0, sizeof(s));
    s.configured = s_af.config.setting_af_area_key != 0u ? 1u : 0u;
    s.allowed = fx_z63_af_overlay_allowed() && af_settings_ready() ? 1u : 0u;
    if (!s.allowed) af_disarm();
    s.selected = s.allowed && s_af.selected ? 1u : 0u;
    if (s.configured && s.allowed) {
        if (s.selected) {
            /* The stock context callback need not run between two status requests. */
            s.focus_mode = af_stock_setting_get(Z63_AF_OVL_FOCUS_KEY);
            s.af_area = af_stock_setting_get(Z63_AF_OVL_AREA_KEY);
            s.subject = af_stock_setting_get(Z63_AF_OVL_SUBJECT_KEY);
            af_context_update(s.focus_mode, s.af_area, s.subject);
        } else {
            s.focus_mode = s_af.focus_mode;
            s.af_area = s_af.af_area;
            s.subject = s_af.subject;
        }
    }
    s.observation_generation = atomic_load_explicit(&s_af.observation_generation, memory_order_acquire);
    memcpy(a->data, &s, sizeof(s));
    a->bytes = (uint32_t)sizeof(s);
    return FX_OK;
}

/* Digital and ADC units differ. Use the camera's evaluated levels, never
 * interpret ADC counts as degrees or trust an uninitialised zero level. */
static int af_thermal_cursors(uint8_t cursor[4])
{
    if (!af_word_is(Z63_AF_TEMP_DIGITAL_STEP, Z63_AF_TEMP_DIGITAL_WORD) ||
        !af_word_is(Z63_AF_TEMP_ADC_STEP, Z63_AF_TEMP_ADC_WORD) ||
        !af_word_is(Z63_AF_TEMP_LEVEL_GET, Z63_AF_TEMP_LEVEL_WORD)) return 0;
    const volatile uint8_t *enabled = fw_view(Z63_AF_TEMP_ENABLED, 1u);
    const volatile uint8_t *levels = fw_view(Z63_AF_TEMP_LEVELS, 64u);
    const volatile uint8_t *digital = fw_view(Z63_AF_TEMP_DIGITAL, 24u);
    const volatile uint8_t *adc = fw_view(Z63_AF_TEMP_ADC, 36u);
    if (!enabled || !levels || !digital || !adc || *enabled != 1u ||
        *(const volatile uint64_t *)(const volatile void *)(levels + 56u) != Z63_AF_TEMP_PROFILE)
        return 0;
    for (unsigned i = 0; i < 4; ++i) {
        if (levels[32u + i] != 1u) return 0;
        const volatile uint8_t *r = i ? adc + (i - 1u) * 12u : digital;
        const unsigned count = i ? 0u : 20u;
        const unsigned start = i ? 2u : 10u;
        cursor[i] = r[count + 1u];
        if (r[count] != 4u || cursor[i] >= 4u) return 0;
        for (unsigned j = 0; j < 4; ++j) {
            const volatile void *sample = r + start + 2u * j;
            const int value = *(const volatile int16_t *)sample;
            if (i ? (value <= 0 || value >= 1007) :
                    (value < -2048 || value > 2047 || value == -880)) return 0;
        }
    }
    /* Three pairs of severity levels, a separate hysteresis flag and an alarm. */
    for (unsigned i = 0; i < 8; ++i)
        if (i == 4u ? levels[16] : *(const volatile uint32_t *)(const volatile void *)(levels + 4u*i))
            return 0;
    return digital[21] == cursor[0] && adc[1] == cursor[1] && adc[13] == cursor[2] &&
           adc[25] == cursor[3] && *enabled == 1u;
}

static int af_idle_photo(void)
{
    if (!fx_z63_af_overlay_selected() || !video_recorder_ready() ||
        fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE) return 0;
    const volatile uint8_t *mode = fw_view(Z63_GRID_MODE_ADDR, 1u);
    return mode && !*mode;
}

static int af_observe(FxZ63AfObservation *o)
{
    o->observation_generation = s_af.observation_generation;
    return o->observation_generation && af_idle_photo() && af_settings_ready() &&
           (s_af.focus_mode == 1u || s_af.focus_mode == 2u) && s_af.af_area == 1u &&
           s_af.subject >= 1u && s_af.subject <= 6u &&
           /* Single frame ignores the stored burst submode (zero means continuous L). */
           af_stock_setting_get(Z63_PHOTO_KEY_DRIVE) == 0u &&
           af_stock_setting_get(Z63_AF_OVL_FOCUS_KEY) == s_af.focus_mode &&
           af_stock_setting_get(Z63_AF_OVL_AREA_KEY) == s_af.af_area &&
           af_stock_setting_get(Z63_AF_OVL_SUBJECT_KEY) == s_af.subject &&
           af_thermal_cursors(o->cursor) && o->observation_generation == s_af.observation_generation &&
           fx_z63_af_overlay_selected();
}

static uint64_t af_area_key(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    return (uint64_t)x << 48 | (uint64_t)y << 32 | (uint64_t)w << 16 | h;
}

static int af_same_view(void)
{
    DsArea area;
    return s_af.observed_area && ds_cam_live(&area) &&
           s_af.observed_area == af_area_key(area.x, area.y, area.w, area.h);
}

/* Only the AF owner's scene has a short lease. A stalled worker must not
 * leave a focus box on screen or hide another module's scene. */
static int af_scene_admit(uint64_t token)
{
    const uint64_t stamp = atomic_exchange(&s_af.observed_at, 0u);
    FxZ63AfObservation o;
    if (!stamp || (s_af.scene_token && s_af.scene_token != token) ||
        fw_ticks() - stamp >= fw_rate() / 4u || !af_observe(&o) || !af_same_view() ||
        o.observation_generation != s_af.observed_generation) {
        af_rollback_selection();
        return 0;
    }
    s_af.submitted_at = stamp;
    s_af.scene_token = token;
    return 1;
}

#endif
