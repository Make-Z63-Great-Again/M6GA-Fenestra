#ifndef Z63_RECLAIM_H
#define Z63_RECLAIM_H

/* Called exclusively by the loader, outside GUI and service locks. */
static void fx_z63_reclaim_tick(FxPortState *s, FxZ63FeatureState *fs, uint64_t now, uint64_t hz) {
    if (!now || !hz || hz > UINT32_MAX) return;
    for (unsigned k = 0; k < 2u; ++k) {
        uint32_t slot = k ? fs->debug_slot : fs->pixel_slot;
        if (!slot || slot > s->capacity || slot > 64u) continue;
        uint64_t mask = UINT64_C(1) << (slot - 1u);
        if (fs->switch_stopping & mask) continue;
        if (!(s->reclaim_slots & mask) || ((s->deferred_slots | fs->isolated_slots) & mask)) continue;
        FxPortModuleWorker *w = s->workers[slot - 1u];
        uint32_t phase = fx_port_worker_phase(w);
        uint64_t *since = &fs->idle_since[k];
        if (phase == FX_PORT_WORKER_ACTIVE && !(fs->stopping_slots & mask)) {
            FxPlatformOwner *owner = s->owners[slot - 1u];
            /* Native controls and resource providers can outlive an EL0 invocation. */
            if (!owner || owner->native_ui || owner->ui_documents || owner->native_resources ||
                (k ? (fx_z63_debug_session() || !fx_z63_debug_ctrl_quiesced(s)) : !fx_z63_pixel_idle(s))) {
                *since = 0u;
                continue;
            }
            if (!*since || now < *since) *since = now;
            if (now - *since < hz * 5u) continue;
            if (!k) {
                fs->pixel_stopping = 1u;
                if (!fx_z63_pixel_idle(s)) { fs->pixel_stopping = 0u; *since = 0u; continue; }
            }
            fs->stopping_slots |= mask;
            *since = now;
            fx_port_worker_shutdown(w);
            continue;
        }
        if (!(fs->stopping_slots & mask) && phase != FX_PORT_WORKER_FAULT) continue;
        uint32_t bytes = 0u;
        FxResult r = phase == FX_PORT_WORKER_QUIESCED ? fx_port_worker_reclaim(w, &bytes) : FX_BUSY;
        if (phase != FX_PORT_WORKER_FAULT && r == FX_BUSY && now >= *since && now - *since < hz * 3u) continue;
        fs->stopping_slots &= ~mask;
        *since = 0u;
        if (r == FX_OK) {
            fs->reclaimed_bytes += bytes;
            ++fs->reclaim_count;
            s->deferred_slots |= mask;
            if (k) { fs->debug_session = 0u; fs->debug_attempt = 0u; }
            else {
                fs->pixel_ticket = (fs->pixel_ticket & ~3u) + 4u;
                fs->pixel_timeout = 0u;
            }
        } else {
            fs->isolated_slots |= mask;
            if (!k) fs->pixel_timeout = 1u;
        }
        if (!k) fs->pixel_stopping = 0u;
        fs->menu2.dirty = 1u;
    }
}
#endif
