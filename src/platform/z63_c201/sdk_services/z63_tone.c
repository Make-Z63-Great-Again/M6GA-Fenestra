#include "z63_tone.h"

#include "fenestra_memory.h"
#include "../port.h"
#include "../log_interlock.h"
#include "../nlog_nr_runtime.h"
#include "../view_assist_runtime.h"

#include <stdatomic.h>

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);

/* The public SDK constants must stay identical to the Port's own keys. */
_Static_assert(FX_Z63_TONE_KEY_FILE_TYPE == FX_Z63_LOG_FILE_TYPE_KEY, "z63.tone file-type key");
_Static_assert(FX_Z63_TONE_KEY_TONE_PRORES == FX_Z63_LOG_TONE_KEY_PRORES, "z63.tone ProRes tone key");
_Static_assert(FX_Z63_TONE_KEY_TONE_H265 == FX_Z63_LOG_TONE_KEY_H265, "z63.tone H.265 tone key");
_Static_assert(FX_Z63_TONE_KEY_VIEW_ASSIST == FX_Z63_VIEW_ASSIST_KEY, "z63.tone View Assist key");
_Static_assert(FX_Z63_TONE_KEY_NLOG_NR_LEVEL == FX_Z63_NLOG_NR_LEVEL_KEY, "z63.tone N-Log NR key");

/* Closed key whitelist. Each entry is a scalar setting the Port already
 * reads or writes through the same native pair. */
static const uint32_t tone_keys[Z63_TONE_KEY_COUNT] = {
    FX_Z63_TONE_KEY_FILE_TYPE,
    FX_Z63_TONE_KEY_TONE_PRORES,
    FX_Z63_TONE_KEY_TONE_H265,
    FX_Z63_TONE_KEY_VIEW_ASSIST,
    FX_Z63_TONE_KEY_MONITOR_VOLUME,
    FX_Z63_TONE_KEY_NRAW_QUALITY,
    FX_Z63_TONE_KEY_NLOG_NR_LEVEL,
};

int z63_svc_tone_key_allowed(uint32_t key)
{
    for (uint32_t i = 0u; i < Z63_TONE_KEY_COUNT; ++i)
        if (tone_keys[i] == key)
            return 1;
    return 0;
}

FxResult z63_svc_tone_resource(const FxServiceRequest *q, FxServiceReply *a)
{
    if (!q || !a || q->arg[3] || q->bytes != 8u)
        return FX_ARGUMENT;
    uint32_t kv[2];
    memcpy(&kv, q->data, sizeof(kv));
    if (!z63_svc_tone_key_allowed(kv[0]))
        return FX_CAPABILITY;
    if (q->arg[2] == FX_Z63_TONE_GET) {
        if (kv[1])
            return FX_ARGUMENT;
        uint32_t value = 0u;
        if (fx_z63_video_native_get(kv[0], &value) != 1u)
            return FX_IO;
        memcpy(a->data, &value, sizeof(value));
        a->bytes = sizeof(value);
        return FX_OK;
    }
    if (q->arg[2] == FX_Z63_TONE_SET) {
        /* A tone/file-type write must not race the Port's own
         * snapshot/restore paths before the application is live. */
        FxZ63PortState *port = fx_z63_port_state();
        if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
            return FX_CAPABILITY;
        if (fx_z63_video_native_set(kv[0], kv[1]) != 1u)
            return FX_IO;
        a->bytes = 0u;
        return FX_OK;
    }
    return FX_ARGUMENT;
}
