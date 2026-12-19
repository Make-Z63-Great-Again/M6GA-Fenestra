#ifndef FENESTRA_Z63_THERMAL_GUARD_H
#define FENESTRA_Z63_THERMAL_GUARD_H

#include <stdint.h>

/* Advisory thermal guard for C2.01 recordings. It reads the four sensors the
 * stock sampler 0x4041237C already collects (SZ, MAIN, WiFi, CFX) and reports
 * WARN/CRITICAL without touching the stock thermal or movie paths. CRITICAL
 * latches until every sensor drops below its warning limit minus hysteresis. */

enum {
    FX_Z63_THERMAL_OK = 0,
    FX_Z63_THERMAL_WARN = 1,
    FX_Z63_THERMAL_CRITICAL = 2,
};

enum {
    FX_Z63_THERMAL_PROFILE_NRAW = 0,
    FX_Z63_THERMAL_PROFILE_PRORES_HQ,
    FX_Z63_THERMAL_PROFILE_PRORES_422,
    FX_Z63_THERMAL_PROFILE_OPEN_GATE,
    FX_Z63_THERMAL_PROFILE_COUNT,
};

enum {
    FX_Z63_THERMAL_SENSOR_SZ = 0,
    FX_Z63_THERMAL_SENSOR_MAIN,
    FX_Z63_THERMAL_SENSOR_WIFI,
    FX_Z63_THERMAL_SENSOR_CFX,
    FX_Z63_THERMAL_SENSOR_COUNT,
};

typedef struct {
    int16_t sz, main, wifi, cfx;
} FxZ63ThermalSample;

typedef struct {
    uint32_t armed;
    uint32_t profile;
    uint32_t state;   /* FX_Z63_THERMAL_*; CRITICAL is sticky */
    uint32_t samples;
    uint32_t alarms;  /* transitions into CRITICAL */
    int16_t peak_c;   /* hottest sensor seen since arm */
    int16_t last_c;   /* hottest sensor in the last sample */
} FxZ63ThermalGuard;

/* Initial conservative policy thresholds, degrees Celsius as reported by the
 * stock sampler; not calibrated on hardware. `profile` selects the load
 * margin. Returns 0 for an unknown profile or sensor. */
int fx_z63_thermal_guard_limits(uint32_t profile, uint32_t sensor,
                                int16_t *warn_c, int16_t *critical_c);
void fx_z63_thermal_guard_arm(FxZ63ThermalGuard *guard, uint32_t profile);
void fx_z63_thermal_guard_disarm(FxZ63ThermalGuard *guard);
uint32_t fx_z63_thermal_guard_sample(FxZ63ThermalGuard *guard,
                                     FxZ63ThermalSample sample);
uint32_t fx_z63_thermal_guard_state(const FxZ63ThermalGuard *guard);

#endif
