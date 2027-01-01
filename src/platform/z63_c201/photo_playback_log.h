/* H22: loader task only. Producers in photo_playback_probe.S.inc never touch media. */
#include "module_services/recording_state.h"
#include "module_services/core/power_status.h"

typedef struct {
    _Atomic uint32_t lock, sequence;
    _Atomic uint64_t events[64];
    uint32_t seen, saved, changed, attempted, retries, page;
} HifTrace;
_Static_assert(sizeof(HifTrace) == 544u, "playback probe layout");
/* The bootstrap-only link does not include service gates. */
#pragma weak fx_z63_recording_phase
extern HifTrace fx_z63_hif_events __attribute__((weak, visibility("hidden")));

static int hif_log_save(FxPortState *s, uint32_t end, uint32_t page, uint32_t now)
{
    static const char names[][13] = {"HIFPBA.TXT", "HIFPBB.TXT"};
    Text t;
    t.n = 0u;
    put(&t, "H22 playback");
    field(&t, " cycle=", s->warm_count);
    field(&t, " loader_ms=", ms(s->loader_start, fx_load_frq_hz()));
    field(&t, " uptime_ms=", now);
    field(&t, " through=", end);
    for (uint32_t n = end > 64u ? end - 64u : 0u; n < end; ++n) {
        uint64_t event = atomic_load_explicit(&fx_z63_hif_events.events[n & 63u], memory_order_acquire);
        if ((uint32_t)(event >> 32) != n + 1u) return 0;
        uint32_t value = (uint32_t)event & 65535u;
        field(&t, "\r\n#", n + 1u);
        switch ((event >> 24) & 255u) {
        case 1:
            field(&t, " path=", value);
            break;
        case 2: field(&t, " decode_rc=", value); break;
        case 3: field(&t, " display_submit=", value); break;
        case 4: field(&t, " job_error=", value); break;
        case 5: field(&t, " list_sdr_key16=", value); break;
        case 6: field(&t, " one_sdr_key16=", value); break;
        case 7:
        case 8:
        case 9: {
            uint32_t kind = (uint32_t)(event >> 24) & 255u;
            field(&t, kind == 7u ? " buf_a_key16=" :
                      kind == 8u ? " buf_b_key16=" : " reject_key16=", value);
            field(&t, " view=", (uint32_t)(event >> 16) & 255u);
            break;
        }
        case 10: field(&t, " reject_key_hi=", value); break;
        case 11: field(&t, " reject_kind=", value); break;
        case 12: field(&t, " reject_w0_lo=", value); break;
        case 13: field(&t, " nef_hevc_key16=", value); break;
        case 14: field(&t, " ui_a_key16=", value); break;
        case 15: field(&t, " ui_b_key16=", value); break;
        default: return 0;
        }
    }
    put(&t, "\r\nEND\r\n");
    return !fx_z63_recording_phase() && !power_status_refuses(POWER_WRITE_FILE) &&
           save(s, names[page & 1u], &t);
}

void fx_z63_hif_log_tick(FxPortState *s)
{
    HifTrace *trace = &fx_z63_hif_events;
    if (!&fx_z63_hif_events || !fx_z63_recording_phase) return;
    uint32_t end = atomic_load_explicit(&fx_z63_hif_events.sequence, memory_order_acquire);
    if (end == trace->saved) return;
    uint32_t now = ms(fx_load_ticks_now(), fx_load_frq_hz());
    if (end != trace->seen) {
        trace->seen = end;
        trace->changed = now;
        trace->retries = 0u;
        return;
    }
    if (now - trace->changed < 1200u || now - trace->attempted < 2500u || trace->retries >= 3u ||
        fx_z63_recording_phase() || !live(s) || power_status_refuses(POWER_WRITE_FILE)) return;
    trace->attempted = now;
    ++trace->retries;
    if (hif_log_save(s, end, trace->page, now)) {
        trace->saved = end;
        ++trace->page;
    }
}
