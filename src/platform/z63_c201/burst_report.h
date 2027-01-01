/* The single loader task publishes only settled, cumulative snapshots. */
#include "module_services/burst_diag.h"
#pragma weak fx_z63_burst_trace

static int burst_save(FxPortState *s, FxZ63BurstTrace *trace, uint32_t seq, uint32_t now)
{
    static const char names[][13] = {"BURSTA.TXT", "BURSTB.TXT"};
    Text t;
    t.n = 0u;
    put(&t, "C burst cumulative");
    field(&t, " cycle=", s->warm_count);
    field(&t, " loader_ms=", ms(s->loader_start, fx_load_frq_hz()));
    field(&t, " uptime_ms=", now);
    field(&t, "\r\ncandidates=", trace->candidates);
    field(&t, " throttles=", trace->throttles);
    field(&t, " stop_events=", trace->stops);
    field(&t, " min_available=", trace->min_free);
    field(&t, "\r\nfirst_reason=", trace->first_reason);
    field(&t, " first_at=", trace->first_at);
    field(&t, " first_available=", trace->first_free);
    field(&t, " first_inflight=", trace->first_flight);
    field(&t, "\r\nlast_available=", trace->last_free);
    field(&t, " last_inflight=", trace->last_flight);
    put(&t, "\r\nEND\r\n");
    return !fx_z63_recording_phase() && !power_status_refuses(POWER_WRITE_FILE) &&
           seq == trace->sequence && save(s, names[trace->page & 1u], &t);
}

void fx_z63_burst_log_tick(FxPortState *s)
{
    if (!&fx_z63_burst_trace || !fx_z63_recording_phase) return;
    FxZ63BurstTrace *trace = &fx_z63_burst_trace;
    uint32_t seq = trace->sequence;
    if ((seq & 1u) || seq == trace->saved) return;
    uint32_t now = ms(fx_load_ticks_now(), fx_load_frq_hz());
    if (seq != trace->seen) {
        trace->seen = seq;
        trace->changed = now;
        trace->retries = 0u;
        return;
    }
    if (now - trace->changed < 2500u || now - trace->attempted < 3000u ||
        trace->retries >= 3u || fx_z63_recording_phase() || !live(s) ||
        power_status_refuses(POWER_WRITE_FILE)) return;
    trace->attempted = now;
    ++trace->retries;
    if (burst_save(s, trace, seq, now)) {
        trace->saved = seq;
        ++trace->page;
    }
}
