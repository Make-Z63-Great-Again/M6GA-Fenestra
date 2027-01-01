#pragma once

static void fill_clip_meta(uint32_t id, FxZ63GyroClipMeta *meta)
{
    memset(meta, 0, sizeof(*meta));
    const GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
    uint64_t start = atomic_load_explicit(&slot->start_ticks, memory_order_acquire);
    uint64_t last = atomic_load_explicit(&slot->last_ticks, memory_order_acquire);
    uint32_t tick_hz = atomic_load_explicit(&slot->tick_hz, memory_order_acquire);
    uint32_t samples = atomic_load_explicit(&slot->samples, memory_order_acquire);
    uint32_t dropped = atomic_load_explicit(&slot->dropped, memory_order_acquire);
    uint32_t fps_num = atomic_load_explicit(&slot->fps_num, memory_order_acquire);
    uint32_t fps_den = atomic_load_explicit(&slot->fps_den, memory_order_acquire);
    uint32_t fps_src = atomic_load_explicit(&slot->fps_source, memory_order_acquire);
    uint32_t base_ppb = slot->base_ppb;
    uint32_t ref_num = slot->ref_num;
    uint32_t ref_den = slot->ref_den;
    uint32_t calibrated = slot->calibrated;

    uint64_t duration = (start != UINT64_MAX && last != UINT64_MAX && last >= start)
        ? (last - start) : 0u;
    uint32_t sample_hz = fxi_gyro_calc_sample_rate_hz(samples, duration, tick_hz);
    uint32_t fps_scaled = 0u;
    uint32_t gscale_ppb = fxi_gyro_calc_gscale_ppb(base_ppb, fps_num, fps_den,
                                                   ref_num, ref_den, &fps_scaled);
    uint32_t flags = FX_Z63_GYRO_SCALE_BASE_ONLY;
    if (fps_scaled) flags |= FX_Z63_GYRO_SCALE_FPS_SCALED;
    if (sample_hz) flags |= FX_Z63_GYRO_SCALE_MEASURED_RATE;
    /* A reference-rate calibration needs a valid rate for this clip. */
    if (calibrated && (!ref_num || fps_scaled)) flags |= FX_Z63_GYRO_SCALE_CALIBRATED;

    /* GRAW2 stores unscaled publications. A video-rate calibration
     * from the legacy EVR stream cannot describe this source. */
    if (atomic_load_explicit(&fxi_gyro.ring.packets, memory_order_acquire)) {
        gscale_ppb = ref_num = ref_den = 0u;
        flags &= FX_Z63_GYRO_SCALE_MEASURED_RATE;
    }
    meta->start_ticks = start;
    meta->duration_ticks = duration;
    meta->tscale_fs = fxi_gyro_calc_tscale_fs(tick_hz);
    meta->version = FX_Z63_GYRO_META_VERSION;
    meta->id = id;
    meta->tick_hz = tick_hz;
    meta->samples = samples;
    meta->dropped = dropped;
    meta->sample_rate_hz = sample_hz;
    meta->fps_num = fps_num;
    meta->fps_den = fps_den;
    meta->fps_source = fps_src;
    meta->gscale_ppb = gscale_ppb;
    meta->ref_fps_num = ref_num;
    meta->ref_fps_den = ref_den;
    meta->rec_size = atomic_load_explicit(&slot->rec_size, memory_order_acquire);
    meta->rec_file_type = atomic_load_explicit(&slot->rec_file_type, memory_order_acquire);
    meta->scale_flags = flags;
}
