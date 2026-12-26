/* Placeholders for services outside the 2B and 3A harnesses. */
static FxResult stub_ms_call(FxPlatformOwner *o, uint32_t op, const FxServiceRequest *q, FxServiceReply *a) {
    (void)o; (void)op; (void)q; (void)a; return FX_OK;
}
static void stub_ms_stop(void) {}
const FxZ63ModuleService fx_z63_audio_capture_filter_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_ai_model_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_gyro_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_nlog_nr_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_desqueeze_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_blacklevel_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_raw_precapture_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_nraw_tier_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_r3d_ne_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_photo_enhance_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_photo_tools_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_af_overlay_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_fn3_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_video_color_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_video_tone_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_video_log_display_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_opengate_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_log_curve_query_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_legacy_tone_service = { .call = stub_ms_call, .stop = stub_ms_stop };
const FxZ63ModuleService fx_z63_video_photo_log_service = { .call = stub_ms_call, .stop = stub_ms_stop };
void fx_z63_burst_c40_shutdown(void) {}
void fx_z63_gyro_tick(void) {}
void fx_z63_nlog_nr_tick(void) {}
void fx_z63_ai_native_stop(void) {}
void fx_z63_monitor_native_stop(void) {}
void fx_z63_photo_native_stop(void) {}
void fx_z63_imenu_stop(void) {}
void fx_z63_video_native_stop(void) {}
void fx_z63_menu_clear_page_overrides(void) {}
