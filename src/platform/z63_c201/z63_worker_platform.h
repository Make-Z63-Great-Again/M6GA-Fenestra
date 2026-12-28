#ifndef FX_Z63_WORKER_PLATFORM_H
#define FX_Z63_WORKER_PLATFORM_H

#include "services/camera_events/port_camera_events.h"
#include "z63_menu_registry.h"

/* Enforce the same service list even when a WLM omits a manifest dependency. */
static const struct {
    uint32_t caps, slots, places, count;
    const char *names[Z63_PORTABLE_BINDINGS];
} portable __asm__("fx_z63_portable_policy") __attribute__((used))
#ifdef __ELF__
    __attribute__((retain))
#endif
    = {
    Z63_PORTABLE_CAPS, Z63_PORTABLE_COUNT, Z63_MENU2_SUPPORTED_PLACES, Z63_PORTABLE_BINDINGS,
    {FX_Z63_GATE_BINDING, FX_Z63_MENU_BINDING, FX_Z63_EVENTS_BINDING, "core.time", "core.self", "core.schedule",
     "camera.display.scene", "z63.log_curve", "module.memory",
     "camera.power.status", "camera.exposure.highlight", "camera.af.prefer",
     "camera.video.quality", "camera.photo.log", "camera.audio.capture_filter",
     "camera.display.grid", "camera.video.desqueeze", "camera.system.language",
     "camera.ui.theme", "camera.video.orientation", "camera.stabilizer.guide",
     "z63.raw.precapture", "camera.photo.enhance", "camera.video.log_display",
     "camera.af.subject_overlay"}
};

static const FxPlatform *z63_worker_platform(FxPortState *s, uint32_t i, uint64_t caps) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 0;
    if (i >= atomic_load(&fs->menu2.catalog_count)) return s->static_gates ? 0 : &fs->platform;
    if (fs->menu2.boot_bits[i] < Z63_PORTABLE_FIRST) return &fs->platform;
    if (caps & ~(uint64_t)portable.caps) return 0;
    if (!fs->portable_platform.count) {
        uint32_t count = 0u;
        for (uint32_t j = 0; j < fs->platform.count; ++j)
            for (uint32_t k = 0; k < portable.count; ++k)
                if (id_eq(fs->bindings[j].name, portable.names[k])) {
                    fs->portable_bindings[count++] = fs->bindings[j];
                    break;
                }
        if (!count) return 0;
        fs->portable_platform = fs->platform;
        fs->portable_platform.bindings = fs->portable_bindings;
        fs->portable_platform.count = count;
    }
    return &fs->portable_platform;
}

#endif
