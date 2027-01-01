/* Snapshot selected versus committed state and the consumers of each table.
 * This runs on the single report task. UI fields and counters are independent. */
#include "module_services/color_observe.h"
#pragma weak fx_color_obs
#pragma weak color_report
static int color_write(FxPortState *s) {
    _Static_assert(23u * (CO_COUNT + 3u) * 11u + 320u <= sizeof(((Text *)0)->data), "color report bounds");
    Text t;
    t.n = 0;
    put(&t, "H22.22 cumulative counters; time session phase view fileHash error commit active stage pr rgb nlg m1 va colr nctg mode rowIn rowSrcLow rowBytes vaIn vaNative m1In colrIn badgeIn badge rowGate vaHash gamut hud menu");
    uint32_t end = color_report.count;
    /* Preserve the first matching submission across long recording sessions.
     * Keep chronological order, with no duplicate before the ring wraps. */
    uint32_t first = end > 23u ? end - 23u : 0u;
    uint32_t pinned = color_report.first_hud_seq;
    for (uint32_t i = first; i < end; ++i) {
        const ColorSample *row = (i == first && pinned && pinned <= first)
            ? &color_report.first_hud : &color_report.rows[i % 23u];
        field(&t, "\r\n", row->at);
        field(&t, " ", row->session);
        field(&t, " ", row->phase);
        for (unsigned j = 0; j < CO_COUNT; ++j) field(&t, " ", row->v[j]);
    }
    put(&t, "\r\nEND\r\n");
    return live(s) && !fx_z63_recording_phase() && !power_status_refuses(POWER_WRITE_FILE) &&
           save(s, color_report.page & 1u ? "COLORB.TXT" : "COLORA.TXT", &t);
}

#pragma weak fx_z63_recording_snapshot
static void color_tick(FxPortState *s) {
    if (!&color_report || !&fx_color_obs || !fx_z63_recording_snapshot || !fx_z63_recording_phase) return;
    uint32_t now = ms(fx_load_ticks_now(), fx_load_frq_hz());
    FxZ63RecordingSnapshot take = fx_z63_recording_snapshot();
    ColorSample row = {.at=now, .phase=take.phase, .session=take.session};
    uint32_t count = color_report.count;
    const ColorSample *prev = &color_report.rows[(count ? count-1u : 0u) % 23u];
    int changed = row.phase != prev->phase || row.session != prev->session;
    for (unsigned i = 0; i < CO_COUNT; ++i) {
        row.v[i] = atomic_load_explicit(&fx_color_obs[i], memory_order_relaxed);
        if ((i <= CO_PR || i == CO_VA_HASH || i == CO_GAMUT || i == CO_MENU) && row.v[i] != prev->v[i]) changed = 1;
    }
    /* Redrawing an unchanged icon must not delay the idle flush forever. */
    uint32_t icon = row.v[CO_HUD] & 65535u;
    if (icon != (prev->v[CO_HUD] & 65535u)) changed = 1;
    uint32_t active = row.v[CO_ACTIVE] & 15u;
    if (!color_report.first_hud_seq && (row.v[CO_ACTIVE] & 256u) &&
        (row.v[CO_VIEW] & 15u) == active && row.v[CO_COMMIT] == 256u &&
        ((active == 1u && icon == 0x7015u) || (active == 2u && icon == 0x7017u) ||
         (active == 0u && icon == 0xa7cu))) {
        color_report.first_hud = row;
        color_report.first_hud_seq = count + 1u;
        changed = 1;
    }
    if (changed) {
        color_report.rows[count % 23u] = row;
        color_report.count++;
        color_report.changed = now;
        color_report.retries = 0;
    }
    if (take.phase || color_report.saved == color_report.count || now-color_report.changed < 900u ||
        now-color_report.last < 3000u || color_report.retries >= 3u ||
        !live(s) || power_status_refuses(POWER_WRITE_FILE)) return;
    color_report.last = now;
    ++color_report.retries;
    if (color_write(s)) {
        color_report.saved = color_report.count;
        ++color_report.page;
    }
}
