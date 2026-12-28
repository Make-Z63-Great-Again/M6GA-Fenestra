/* Z6III C2.01 FxPortFeatureHooks glue: merged platform bindings, deferred
 * gate/font/first-boot ticks, PLUGINS subdir probing, and safe shutdown.
 * Zero .data/.bss: all mutable state lives in FxZ63FeatureState. */
#include "z63_features.h"
#include "module_services/registry.h"
#include "z63_worker_platform.h"
#include "module_services/port_abi/port_r3d_ne.h"
#include "module_services/port_abi/port_nlog_nr.h"
#include "module_services/port_abi/port_photo_tools.h"
#include "module_services/opengate_glue.h"
#include "native_menus/video_native_pages.h"
#include "native_menus/imenu_strip.h"
#include "native_menus/photo_native_pages.h"
#include "native_menus/monitor_native_pages.h"
#include "native_menus/ai_native_pages.h"
#include "native_menus/menu3_projection.h"
#include "z63_debug_control.h"
#include "native_menus/menu2_projection.h"
#include "fenestra_memory.h"

extern void fx_z63_blacklevel_set_monitor_cb(int (*cb)(uint64_t window)); extern void fx_z63_ai_model_tick(void);
#pragma weak fx_z63_m3_proj_tick_shortcuts
#pragma weak fx_z63_demand_loader_tick
#pragma weak fx_z63_demand_shutdown
#pragma weak fx_z63_ai_model_tick


static int binding_name_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    for (uint32_t i = 0u; i < 64u; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

static int merge_binding(FxNamedBinding *dst, uint32_t *count, const FxNamedBinding *entry, int replace) {
    for (uint32_t i = 0u; i < *count; ++i) {
        if (binding_name_eq(dst[i].name, entry->name)) {
            if (!replace) return 0;
            dst[i] = *entry;
            return 1;
        }
    }
    if (*count >= Z63_MAX_MERGED_BINDINGS) return 0;
    dst[(*count)++] = *entry;
    return 1;
}

static uint32_t register_abi_bindings(FxZ63FeatureState *fs, const FxPlatform *base) {
    memcpy(fs->bindings, base->bindings, base->count * sizeof(FxNamedBinding));
    uint32_t n = base->count;
    /* Both card.files path lengths resolve this function from the merged platform. */
    for (uint32_t i = 0; i < n; ++i) {
        FxNamedBinding *b = &fs->bindings[i];
        if (b->kind == FX_BIND_FUNCTION && b->abi == FX_CALL_U64_8 && b->address &&
            binding_name_eq(b->name, "camera.card.open"))
            b->address = (uintptr_t)fx_z63_plugin_card_open;
    }
    /* Stable local symbols let the PIE verifier check the actual built-in names. */
    static const FxNamedBinding abi_bindings[] __asm__("fx_z63_abi_bindings") = {
        {
            .name = FX_Z63_GATE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
            .version = FX_Z63_GATE_VERSION, .flags = FX_BIND_PROVIDER,
            .capabilities = FX_SDK_BINDING, .address = (uintptr_t)fx_z63_gate_resource,
        },
        {
            .name = FX_Z63_MENU_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
            .version = FX_Z63_MENU_VERSION, .flags = FX_BIND_PROVIDER,
            .capabilities = FX_SDK_BINDING, .address = (uintptr_t)fx_z63_menu_resource,
        },
        {
            .name = FX_Z63_FONT_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
            .version = FX_Z63_FONT_VERSION, .flags = FX_BIND_PROVIDER,
            .capabilities = FX_SDK_BINDING, .address = (uintptr_t)fx_z63_font_resource,
        },
        {
            .name = FX_Z63_CALLBACK_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
            .version = FX_Z63_CALLBACK_VERSION, .flags = FX_BIND_PROVIDER,
            .capabilities = FX_SDK_BINDING, .address = (uintptr_t)fx_z63_callback_resource,
        },
        {
            .name = FX_Z63_CARD_CONFIG_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
            .version = FX_Z63_CARD_CONFIG_VERSION, .flags = FX_BIND_PROVIDER,
            .capabilities = FX_SDK_BINDING, .address = (uintptr_t)fx_z63_card_config_resource,
        },
        {
            .name = FX_Z63_FILE_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
            .version = FX_Z63_FILE_VERSION, .flags = FX_BIND_PROVIDER,
            .capabilities = FX_SDK_BINDING | FX_SDK_FILES,
            .address = (uintptr_t)fx_z63_file_resource,
        },
        {
            .name = FX_Z63_DEBUG_CONTROL_BINDING, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
            .version = FX_Z63_DEBUG_CONTROL_VERSION, .flags = FX_BIND_PROVIDER,
            .capabilities = FX_SDK_BINDING,
            .address = (uintptr_t)fx_z63_debug_ctrl_resource,
        },
    };
    for (uint32_t i = 0u; i < sizeof(abi_bindings) / sizeof(abi_bindings[0]); ++i)
        if (!merge_binding(fs->bindings, &n, &abi_bindings[i], 1)) return 0;
    return n;
}

static int add_service_binding(FxZ63FeatureState *fs, uint32_t *n, const char *name, uint32_t version, uint32_t id) {
    FxNamedBinding entry = {
        .name = name, .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
        .version = version, .flags = FX_BIND_PROVIDER,
        .capabilities = id == FX_Z63_MS_DISPLAY_SCENE ? (FX_SDK_BINDING | FX_SDK_MENU) : FX_SDK_BINDING,
        .bytes = id, .address = (uintptr_t)fx_z63_module_service_resource,
    };
    return merge_binding(fs->bindings, n, &entry, id < FX_Z63_MS_END);
}

static uint32_t register_z63_bindings(FxZ63FeatureState *fs, const FxPlatform *base) {
    uint32_t n = register_abi_bindings(fs, base);
    if (!n) return 0;
    static const struct { const char *name; uint32_t ver, id; } k_ms[] __asm__("fx_z63_builtin_bindings") = {
        {"camera.system.language", 1u, FX_Z63_MS_LANGUAGE},
        {"camera.display.grid", 1u, FX_Z63_MS_GRID},
        {"camera.photo.wav_shutter", 2u, FX_Z63_MS_SHUTTER_SOUND},
        {"camera.video.orientation", 1u, FX_Z63_MS_ORIENTATION},
        {"camera.power.status", 1u, FX_Z63_MS_POWER_STATUS},
        {"camera.exposure.highlight", 1u, FX_Z63_MS_HIGHLIGHT},
        {"camera.af.subjects", 1u, FX_Z63_MS_AF_SUBJECTS},
        {"camera.af.prefer", 1u, FX_Z63_MS_AF_PREFER},
        {"camera.ui.theme", 1u, FX_Z63_MS_UI_THEME},
        {"camera.audio.record", 1u, FX_Z63_MS_RECORD_SOUND},
        {"camera.photo.finish", 1u, FX_Z63_MS_PHOTO_FINISH},
        {"camera.photo.log", 1u, FX_Z63_MS_PHOTO_LOG},
        {"camera.video.photo_log", 1u, FX_Z63_MS_VIDEO_PHOTO_LOG},
        {"camera.stabilizer.guide", 1u, FX_Z63_MS_STABILIZER},
        {"camera.video.quality", 2u, FX_Z63_MS_H265_RATE},
        {"camera.video.prores", 1u, FX_Z63_MS_PRORES_GRADE},
        {"module.memory", 1u, FX_Z63_MS_MODULE_MEMORY},
        {"camera.display.scene", 1u, FX_Z63_MS_DISPLAY_SCENE},
        {"camera.audio.capture_filter", 1u, FX_Z63_MS_AUDIO_FILTER},
        {"camera.ai.model", 1u, FX_Z63_MS_AI_MODEL},
        {"camera.motion.gyro", 1u, FX_Z63_MS_GYRO},
        {"z63.nlog_nr", 2u, FX_Z63_MS_NLOG_NR},
        {"camera.video.desqueeze", 1u, FX_Z63_MS_DESQUEEZE},
        {"camera.sensor.black_level", 1u, FX_Z63_MS_BLACKLEVEL},
        {"z63.raw.precapture", 1u, FX_Z63_MS_RAW_PRECAPTURE},
        {"camera.video.codec_nraw", 2u, FX_Z63_MS_NRAW_TIER},
        {"camera.video.r3d_ne", 1u, FX_Z63_MS_R3D_NE},
        {"camera.photo.enhance", 2u, FX_Z63_MS_PHOTO_ENHANCE},
        {"camera.photo.tools", 2u, FX_Z63_MS_PHOTO_TOOLS},
        {"camera.af.subject_overlay", 1u, FX_Z63_MS_AF_OVERLAY},
        {"camera.controls.fn3", 1u, FX_Z63_MS_FN3},
        {"camera.video.color", 2u, FX_Z63_MS_VIDEO_COLOR},
        {"z63.log_curve", 1u, FX_Z63_MS_LOG_CURVE_QUERY},
        {"camera.video.tone", 1u, FX_Z63_MS_VIDEO_TONE},
        {"z63.tone", 1u, FX_Z63_MS_LEGACY_TONE},
        {"camera.video.log_display", 2u, FX_Z63_MS_VIDEO_LOG_DISPLAY},
        {"z63.opengate", 2u, FX_Z63_MS_OPENGATE},
    };
    const uint32_t k_ms_count = (uint32_t)(sizeof(k_ms) / sizeof(k_ms[0]));
    for (uint32_t i = 0u; i < k_ms_count; ++i)
        if (!add_service_binding(fs, &n, k_ms[i].name, k_ms[i].ver, k_ms[i].id)) return 0;
#if FX_Z63_SERVICE_COUNT
    for (uint32_t i = 0u; i < FX_Z63_SERVICE_COUNT; ++i) {
        const FxZ63ServiceRegistration *reg = &fx_z63_service_registry[i];
        if (!add_service_binding(fs, &n, reg->name, reg->version, FX_Z63_MS_END + i)) return 0;
    }
#endif
    return n;
}

static int z63_on_state_init(FxPortState *s) {
    fx_port_core_startup(s)->journal.skip_boot_flag = 1u;
    FxZ63FeatureState *fs = fx_port_allocate((uint32_t)sizeof(*fs));
    if (!fs) return 0;
    memset(fs, 0, sizeof(*fs));
    const FxPlatform *base = fx_platform_target();
    if (!base || !base->bindings || base->count > Z63_MAX_MERGED_BINDINGS) {
        fx_port_release(fs);
        return 0;
    }
    uint32_t n = register_z63_bindings(fs, base);
    if (!n) {
        fx_port_release(fs);
        return 0;
    }
    fs->platform = *base;
    fs->platform.bindings = fs->bindings;
    fs->platform.count = n;
    fx_z63_gate_init(fs);
    fx_z63_font_init(fs);
    fx_z63_menu_svc_init(fs);
    fx_z63_core_svcs_init(fs);
    fx_z63_opengate_init(fs);
    (void)fx_z63_debug_ctrl_init(fs);
    /* Bound retained use of the shared Heap so file staging can still proceed. */
    s->session_heap_left = 1088u * 1024u;
    s->feature_state = fs;
    return 1;
}

static void z63_on_state_free(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return;
    fx_z63_debug_ctrl_free(s, fs);
    fx_z63_menu_svc_free(fs);
    for (uint32_t i = 0u; i < Z63_NATIVE_PAGE_COUNT; ++i)
        if (fs->projection.overflow[i]) fx_port_release(fs->projection.overflow[i]);
    fx_port_release(fs);
    s->feature_state = 0;
}

static const FxPlatform *z63_platform_view(FxPortState *s, const FxPlatform *base) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    return (fs && fs->platform.bindings && fs->platform.count) ? &fs->platform : base;
}

void fx_z63_sync_text_styles(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !atomic_load_explicit(&s->menu_attached, memory_order_acquire)) return;
    uint32_t tries = 0u;
    for (; tries < 500u; ++tries) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_strong_explicit(&s->text_lock, &expected, 1u,
                memory_order_acquire, memory_order_relaxed)) break;
#ifdef FX_FREESTANDING
        (void)FX_PORT_FN(FX_PORT_TASK_DELAY, int32_t (*)(uint32_t))(1u);
#endif
    }
    if (tries == 500u) return;
    FxNativeTextBank *bank = atomic_load_explicit(&s->text_bank, memory_order_acquire);
    if (bank && bank->fonts && bank->stock == FX_PORT_TEXT_BASE && bank->capacity > Z63_TEXT_CAT_OTHER) {
        /* The map selects a locale style. In zh-CN the Setup row and compact styles both use face 2, at 38 and 30. */
        const uint8_t row = bank->fonts[FX_PORT_SETUP_TEMPLATE_TEXT_ID];
        const uint8_t compact = 2u;
        bank->font_default = atomic_load_explicit(&fs->font.font_active, memory_order_acquire) ? compact : row;
        memset(bank->fonts + bank->stock, bank->font_default, bank->capacity - bank->stock);
        /* Match all menu row titles to the stock Setup row style; keep help & values compact. */
        static const uint8_t labels[] = {0u, 1u, 2u, 4u, 7u, 11u, 12u, 16u, 20u, 21u, 22u, 23u, 25u};
        for (uint32_t i = 0u; i < sizeof(labels); ++i) bank->fonts[FX_PORT_TEXT_BASE + labels[i]] = row;
        bank->fonts[Z63_TEXT_MASTER] = row;
        if (bank->capacity > Z63_TEXT_PLUGIN_COUNT) bank->fonts[Z63_TEXT_PLUGIN_COUNT] = row;
        memset(bank->fonts + Z63_TEXT_CAT_PHOTO, row, Z63_TEXT_CAT_SYSTEM_T - Z63_TEXT_CAT_PHOTO + 1u);
        bank->fonts[Z63_TEXT_DEV_MODE] = row;
        bank->fonts[Z63_TEXT_RESTORE] = row;
        bank->fonts[Z63_TEXT_ABOUT_ENTRY] = row;
        for (uint32_t i = 0u; i < Z63_ABOUT_ROWS; ++i)
            bank->fonts[Z63_TEXT_ABOUT_ROWS + i * 2u] = row;
        memset(bank->fonts + Z63_TEXT_EMPTY, row, Z63_TEXT_CAT_OTHER - Z63_TEXT_EMPTY + 1u);
        if (bank->capacity >= Z63_TEXT_PHOTO_NATIVE_BASE + 8u)
            memset(bank->fonts + Z63_TEXT_PHOTO_NATIVE_BASE, row, 8u);
        for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
            uint32_t tid = Z63_TEXT_M2_BASE + i * Z63_TEXT_M2_STRIDE;
            if (tid < bank->capacity) bank->fonts[tid] = row;
        }
        if (bank->capacity > Z63_TEXT_LIST_BASE) {
            uint32_t list_n = bank->capacity - Z63_TEXT_LIST_BASE;
            if (list_n > FX_Z63_MENU2_LIST_MAX) list_n = FX_Z63_MENU2_LIST_MAX;
            memset(bank->fonts + Z63_TEXT_LIST_BASE, row, list_n);
        }
        if (bank->capacity >= Z63_TEXT_VN_BASE + 2u) {
            bank->fonts[Z63_TEXT_VN_BASE + 0u] = row;
            bank->fonts[Z63_TEXT_VN_BASE + 1u] = row;
        }
        for (uint32_t i = 0u; i < Z63_M3_RENDER_SLOTS; ++i) {
            uint32_t tid = Z63_TEXT_M3_BASE + i * Z63_TEXT_M3_STRIDE;
            if (tid < bank->capacity) bank->fonts[tid] = row;
        }
        if (bank->capacity >= Z63_TEXT_OG_BASE + 6u)
            memset(bank->fonts + Z63_TEXT_OG_BASE, row, 6u);
        atomic_thread_fence(memory_order_release);
    }
    atomic_store_explicit(&s->text_lock, 0u, memory_order_release);
}

static void z63_on_menu_attached(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return;
    if (atomic_load_explicit(&fs->font.font_active, memory_order_acquire))
        fx_z63_sync_text_styles(s);
    fx_z63_bind_core_menu_help(s);
}

#pragma weak fx_z63_photo_sdr_bind
static int init_photo_menu(void) {
    FxZ63PhotoNativeConfig pcfg;
    memset(&pcfg, 0, sizeof(pcfg));
    pcfg.raw_text       = Z63_TEXT_PHOTO_NATIVE_BASE + 0u;
    pcfg.text_43        = Z63_TEXT_PHOTO_NATIVE_BASE + 1u;
    pcfg.text_239       = Z63_TEXT_PHOTO_NATIVE_BASE + 2u;
    pcfg.text_6524      = Z63_TEXT_PHOTO_NATIVE_BASE + 3u;
    pcfg.sdr_row_text   = Z63_TEXT_PHOTO_NATIVE_BASE + 4u;
    pcfg.sdr_title_text = Z63_TEXT_PHOTO_NATIVE_BASE + 5u;
    pcfg.sdr_jpeg_text  = Z63_TEXT_PHOTO_NATIVE_BASE + 6u;
    pcfg.sdr_heif_text  = Z63_TEXT_PHOTO_NATIVE_BASE + 7u;
    FxZ63PhotoNativeCallbacks ops = {0};
    if (fx_z63_photo_sdr_bind) fx_z63_photo_sdr_bind(&pcfg, &ops);
    return fx_z63_photo_native_init(&pcfg, &ops);
}

static int init_monitor_menu(void) {
    if (!fx_z63_monitor_native_init(0)) return 0;
    fx_z63_blacklevel_set_monitor_cb(fx_z63_monitor_page_active);
    return 1;
}

__attribute__((weak)) extern void fx_z63_video_color_bind_native(
    uint32_t text_slog3, uint32_t text_log3g10, uint32_t text_help);
__attribute__((weak)) extern void fx_z63_ai_model_bind_native(void);

static int init_ai_menu(void) {
    if (fx_z63_ai_model_bind_native) fx_z63_ai_model_bind_native();
    return fx_z63_ai_native_init();
}

static int init_video_menu(void) {
    if (!fx_z63_video_native_init()) return 0;
    if (fx_z63_video_color_bind_native)
        fx_z63_video_color_bind_native(Z63_TEXT_VN_BASE,
                                       Z63_TEXT_VN_BASE + 1u,
                                       Z63_TEXT_VN_BASE + 2u);
    return 1;
}

static void native_menu_tick(FxZ63FeatureState *fs) {
    static int (*const init[])(void) = {init_video_menu, fx_z63_imenu_init,
                                        init_photo_menu, init_monitor_menu, init_ai_menu};
    const uint32_t count = sizeof(init) / sizeof(init[0]);
    if (atomic_exchange_explicit(&fs->native_reset, 0u, memory_order_acq_rel))
        fs->native_ready = fs->native_ticks = 0u;
    if (fs->native_ready == (1u << count) - 1u || fs->native_ticks >= 500u) return;
    /* Spread work across loader ticks, retrying only missing overrides. */
    uint32_t i = fs->native_ticks++ % 10u;
    if (i < count && !(fs->native_ready & (1u << i)) && init[i]())
        fs->native_ready |= 1u << i;
}

static const char *z63_module_subdir(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 0;
    if (!fs->plugins_dir_checked) {
        char path[24];
        static const char base[] = "A:\\FENESTRA\\PLUGINS";
        memcpy(path, base, sizeof(base));
        path[0] = fx_port_active_drive();
        int32_t fd = -1;
        uint32_t rc = fx_port_card_dir_open(path, &fd);
        if (fx_port_media_removed()) return 0;
        if (!rc && fd >= 0) {
            (void)fx_port_card_dir_close(fd);
            if (fx_port_media_removed()) return 0;
            fs->plugins_dir_exists = 1u;
        }
        fs->plugins_dir_checked = 1u;
    }
    return fs->plugins_dir_exists ? "PLUGINS" : 0;
}

static void deferred_menu_tick(FxPortState *s, FxZ63FeatureState *fs, FxStartupService *startup) {
    if (fs->native_ready != 31u || atomic_load(&fs->native_reset)) {
        uint64_t start = fx_load_ticks_now();
        native_menu_tick(fs);
        fs->boot_log.menu_ticks += fx_load_ticks_now() - start;
    }
    /* A blank card reaches READY before the first automatic module load. */
    int loading = fs->first_boot_synced && !atomic_load_explicit(&s->activation, memory_order_acquire) &&
        (atomic_load(&startup->command) || (atomic_load(&startup->desired) & FX_STARTUP_AUTO));
    if (fs->font.retry_ticks && !--fs->font.retry_ticks) fs->font.autoload_done = 0u;
    /* Only standalone fonts need the delay that staggers card I/O. */
    if ((fs->font.pending_handle || fs->native_ticks >= 5u) && !loading && !fs->font.autoload_done &&
        (atomic_load_explicit(&s->phase, memory_order_acquire) == 2u ||
         atomic_load_explicit(&s->boot_settled, memory_order_acquire)) &&
        !atomic_load_explicit(&fs->font.font_active, memory_order_acquire)) {
        uint64_t start = fx_load_ticks_now();
        fx_z63_font_autoload(s);
        fs->boot_log.font_ticks += fx_load_ticks_now() - start;
        if (fs->font.autoload_done && !atomic_load(&fs->font.font_active) &&
            (fs->font.last_error == FX_IO || fs->font.last_error == FX_BUDGET) && ++fs->font.attempts < 3u)
            fs->font.retry_ticks = 10u;
        if (atomic_load_explicit(&fs->font.font_active, memory_order_acquire)) fx_port_refresh_core(s);
    }
}

static void z63_on_loader_ready(FxPortState *s) {
    /* Publish saved switches before any worker can register or persist defaults. */
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || fx_port_media_removed() || atomic_load(&fs->gate.booted)) return;
    uint64_t start = fx_load_ticks_now();
    fx_z63_gate_boot_from_card(s);
    fs->boot_log.gate_ticks += fx_load_ticks_now() - start;
}

static void z63_on_loader_tick(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || fx_port_media_removed()) return;
    FxStartupService *startup = fx_port_core_startup(s);
    if (fx_startup_service_shutting_down(startup)) return;
    fx_z63_arm_usb_boot(s, fs);
    if (!atomic_load_explicit(&s->menu_attached, memory_order_acquire) &&
        fs->menu_ticks < 500u && fs->menu_ticks++ % 10u == 0u)
        fx_port_try_install_menu();
    if (atomic_load_explicit(&fs->gate.booted, memory_order_acquire) &&
        atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) &&
        !fs->first_boot_synced &&
        atomic_load_explicit(&startup->phase, memory_order_acquire) == FX_STARTUP_READY &&
        !startup->abnormal_flag &&
        startup->journal.slot == UINT32_MAX &&
        !(startup->desired & FX_STARTUP_AUTO)) {
        fs->first_boot_synced = 1u;
        (void)fx_startup_service_request(startup, FX_START_AUTO_ON);
    }
    if (fs->first_boot_synced == 1u &&
        atomic_load_explicit(&startup->phase, memory_order_acquire) == FX_STARTUP_READY &&
        (atomic_load_explicit(&startup->desired, memory_order_acquire) & FX_STARTUP_AUTO) &&
        !atomic_load_explicit(&startup->command, memory_order_acquire) &&
        !atomic_load_explicit(&s->activation, memory_order_acquire) &&
        !startup->abnormal_flag) {
        fs->first_boot_synced = 2u;
        startup->automatic_attempted = 0u;
    }
    if (fx_startup_service_shutting_down(startup)) return;
    if (atomic_load_explicit(&s->menu_attached, memory_order_acquire)) {
        fx_z63_refresh_pending_menu(s);
        if (atomic_load_explicit(&fs->gate.booted, memory_order_acquire) &&
            atomic_load_explicit(&fs->gate.master_on, memory_order_acquire))
            deferred_menu_tick(s, fs, startup);
    }
    if (fx_startup_service_shutting_down(startup)) return;
    /* Detaching during a recording can defer restores past master-off. */
    fx_z63_r3d_ne_tick();
    fx_z63_nlog_nr_tick();
    fx_z63_photo_tools_tick();
    fx_z63_opengate_tick(); if (fx_z63_ai_model_tick) fx_z63_ai_model_tick();
    if (atomic_load_explicit(&fs->gate.dirty, memory_order_acquire)) {
        if (fs->gate.retry_ticks) --fs->gate.retry_ticks;
        else {
            if (fx_z63_gate_save_to_card(s) != Z63_GATE_OK) fs->gate.retry_ticks = 50u;
            atomic_store(&fs->menu2.dirty, 1u);
            fx_port_refresh_core(s);
        }
    }
    if (atomic_load_explicit(&fs->gate.booted, memory_order_acquire) &&
        atomic_load_explicit(&fs->gate.master_on, memory_order_acquire)) {
        if (fx_z63_m3_proj_tick_shortcuts) fx_z63_m3_proj_tick_shortcuts(&fs->fn3_edge_prev);
        fx_z63_module_services_tick();
    }
#ifdef FX_CARD_PORT_INPUTS
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    if (atomic_load(&fs->switch_pending)) fx_z63_switch_tick(s, fs);
    if (atomic_load(&fs->update_status)) fx_z63_update_tick(s, fs);
#endif
    if (fx_z63_demand_loader_tick) fx_z63_demand_loader_tick(s, fs);
    if (fs->boot_log.written != 7u && fs->boot_log.retries < 3u && !fx_startup_service_shutting_down(startup))
        fx_z63_boot_log_tick(s, fs);
#endif
}

#ifdef FX_Z63_SHUTDOWN_CLEANUP
/* Flush on the loader before a slow STOP can consume the entire I/O window. */
static void save_shutdown_switches(FxPortState *s, uint32_t ep) {
    extern int fx_z63_app_ready(void);
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (fs && atomic_load(&fs->gate.booted) && atomic_load(&fs->gate.dirty) &&
        !fx_port_media_removed() && fx_z63_app_ready() && fx_card_port_card_mounted() &&
        fx_sd_cleanup_open(&fx_port_core_startup(s)->shutdown_epoch, ep))
        (void)fx_z63_gate_save_to_card(s);
}
#endif

static void z63_on_shutdown_stop(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return;
    if (fx_z63_demand_shutdown) fx_z63_demand_shutdown(s, fs);
    atomic_store_explicit(&fs->gate.dev_mode, 0u, memory_order_release);
    atomic_store_explicit(&fs->projection.pending_open, 0u, memory_order_release);
    fs->projection.pending_ticks = 0u;
    fx_z63_debug_ctrl_shutdown(s);
    fx_z63_module_services_stop_all();
    fx_z63_font_detach(s);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    save_shutdown_switches(s, atomic_load(&fx_port_core_startup(s)->shutdown_epoch));
#endif
}

#ifdef FX_Z63_SHUTDOWN_CLEANUP
int fx_z63_resume(void) {
    extern void fx_card_port_cancel_shutdown(void);
    extern void fx_z63_set_loader_exited(uint32_t);
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !fx_card_port_card_mounted() || s->warm_count >= UINT32_MAX - 1u) return 0;
    FxStartupService *startup = fx_port_core_startup(s);
    if (!fx_startup_service_cancel_shutdown(startup)) return 0;
    fx_z63_set_loader_exited(0u);
    ++s->warm_count;
    s->loader_start = fx_load_ticks_now(); s->load_start = s->load_finish = 0u;
    memset(&s->boot_timing, 0, sizeof(s->boot_timing)); memset(&fs->boot_log, 0, sizeof(fs->boot_log));
    fx_startup_init_profile(&startup->journal, 0, startup->journal.record_identity);
    startup->journal.skip_boot_flag = 1u;
    startup->automatic_attempted = startup->inspect_attempts = startup->progress_renewals = 0u;
    atomic_store(&startup->command, 0u); atomic_store(&startup->phase, FX_STARTUP_UNCHECKED);
    atomic_store(&s->activation, 0u); atomic_store(&s->phase, 0u);
    atomic_store(&s->error, 0u); atomic_store(&s->modules, 0u); atomic_store(&s->boot_settled, 0u);
    fs->plugins_dir_checked = fs->plugins_dir_exists = fs->first_boot_synced = fs->usb_boot_armed = 0u;
    fs->menu_ticks = 0u; fs->font.autoload_done = 0u;
    fs->font.attempts = fs->font.retry_ticks = 0u; fs->font.last_error = FX_OK;
    atomic_store(&fs->native_reset, 1u);
    fx_z63_gate_init(fs); fx_card_port_cancel_shutdown(); s->workers_stopped = 0u;
    return 1;
}
#endif

const FxPortFeatureHooks fx_z63_feature_hooks = {
    .on_state_init = z63_on_state_init,
    .on_state_free = z63_on_state_free,
    .lookup_text_lang = fx_z63_lookup_text_lang,
    .override_core_menu = fx_z63_override_core_menu,
    .lookup_page = fx_z63_lookup_page,
    .row_value = fx_z63_row_value,
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    .on_shutdown_begin = save_shutdown_switches,
#endif
    .on_shutdown_stop = z63_on_shutdown_stop,
    .on_loader_ready = z63_on_loader_ready,
    .on_boot_asset = fx_z63_font_stage_asset,
    .install_switches = fx_z63_install_switches,
#ifdef FX_CARD_PORT_INPUTS
    .safe_format = fx_z63_gate_safe_format,
#endif
    .on_loader_tick = z63_on_loader_tick,
    .platform_view = z63_platform_view,
    .worker_platform = z63_worker_platform,
    .module_subdir = z63_module_subdir,
    .on_menu_attached = z63_on_menu_attached,
    .prepare_menu_page = fx_z63_prepare_menu_page,
    .skip_font_fallback = fx_z63_skip_font_fallback,
    .extra_quiesced = fx_z63_debug_ctrl_quiesced,
    .on_ptp_disconnect = fx_z63_debug_ctrl_on_disconnect,
    .on_ptp_revoke = fx_z63_debug_ctrl_on_revoke,
    .on_ptp_tick = fx_z63_debug_ctrl_on_tick,
    .ptp_backend_extra = fx_z63_debug_ctrl_backend_extra,
    .ptp_owns_queued = fx_z63_debug_ctrl_owns_queued,
};
