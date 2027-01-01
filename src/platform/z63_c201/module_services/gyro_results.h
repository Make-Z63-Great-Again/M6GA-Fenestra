/* Private post-call observers, included by gyro_hooks.c. Only capture scalar
 * fields and the output spans explicitly initialized by the C2.01 callers. */
#ifndef FX_Z63_GYRO_RESULTS_H
#define FX_Z63_GYRO_RESULTS_H

static void copy_result_bytes(uint8_t *out, const volatile uint8_t *in, uint32_t length)
{
    for (uint32_t i = 0; i < length; ++i) out[i] = in[i];
}

static int result_route(uint64_t addr, uint32_t original)
{
    uint32_t word = read_u32_safe(addr);
    return word != original && (word >> 26) == 0x25u;  /* BL */
}

static int result_routes_ready(void)
{
    return result_route(Z63_GYRO_MIX_SITE, Z63_GYRO_MIX_STOCK) &&
           result_route(Z63_GYRO_EIS0_SITE, Z63_GYRO_EIS0_STOCK) &&
           result_route(Z63_GYRO_EIS1_SITE, Z63_GYRO_EIS1_STOCK);
}

static void result_input(FxZ63GyroResultWire *row, uint64_t addr)
{
    const volatile uint8_t *p = fw_view(addr, 12u);
    if (!p) return;
    for (unsigned i = 0; i < 6u; ++i) row->v[i] = motion_i16(p + 2u * i);
    row->flags |= 1u;
}

static void result_mix(FxZ63GyroResultWire *row, uint64_t obj, const uint8_t *out,
                       uint64_t alternate)
{
    memcpy(row->data, out, 8u);
    if (!obj || obj > UINT64_MAX - 0x1a71u) return;
    result_input(row, obj + Z63_GYRO_EVR_SAMPLE_OFFSET);
    const volatile uint8_t *in = fw_view(obj + 0x1a50u, 33u);
    if (in) {
        copy_result_bytes(row->data + 8u, in, 33u);
        row->flags |= 2u;
    }
    /* A non-null alternate object selects a different scale calculation. */
    if (!alternate && !(obj & 3u)) {
        row->context[0] = (uint8_t)gyro_ratio_code(fw_view(obj, 0x3a8u));
        if (row->context[0]) row->flags |= 8u;
    }
}

static void result_eis(FxZ63GyroResultWire *row, uint64_t source, const uint8_t *out)
{
    /* Both callers clear the entire 132-byte block before the stock BL.
     * Keep early returns distinguishable from a normal all-zero result. */
    memcpy(row->data, out, sizeof(row->data));
    const volatile uint8_t *par = fw_view(source, 52u);
    if (!par || (source & 3u)) return;
    copy_result_bytes(row->context, par, 6u);
    copy_result_bytes(row->context + 6u, par + 44u, 2u);
    copy_result_bytes(row->context + 8u, par + 48u, 4u);
    copy_result_bytes(row->context + 12u, par + 40u, 4u);
    row->flags |= 4u;
    if (row->context[7] && motion_u32(row->context + 8u) > 1u) row->flags |= 2u;
    uint64_t input = motion_u32(par + 32u) | ((uint64_t)motion_u32(par + 36u) << 32);
    if (input) result_input(row, input);
}

/* The stock function has already returned. No call here waits for a lock,
 * allocates memory, writes media or changes the stock arguments or output. */
void fx_z63_gyro_result_hook(uint32_t kind, uint64_t source, const uint8_t *output,
                             uint64_t alternate, uint32_t entry_clip, uint64_t entry_lease, uint32_t entry_ticket)
{
    /* A history-only lease cannot lose results. Counting a lock miss here
     * would advertise an invalid v1 result count and suppress the GVR. */
    if (!atomic_load_explicit(&fxi_gyro.ring.result_enabled, memory_order_acquire) ||
        !stream_active() || !entry_lease || kind < 1u || kind > 3u ||
        entry_lease != atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire)) return;
    FxZ63RecordingSnapshot take = fxi_gyro_movie_snapshot();
    if (take.phase != 2u) return;
#if FX_Z63_SERVICE_COUNT
    if (take.session ? fx_z63_recording_open_session(entry_ticket) != take.session : entry_ticket != 0u) return;
#else
    (void)entry_ticket;
#endif
    if (!fxi_gyro_stream_try()) {
        fxi_gyro_missed_result(entry_clip, take.session);
        return;
    }
    FxZ63GyroRing *ring = &fxi_gyro.ring;
    if (!ring->result_enabled || !stream_active() ||
        entry_lease != atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire)) goto done;
    const FxZ63RecordingSnapshot now = fxi_gyro_movie_snapshot();
    if (now.phase != 2u || now.session != take.session) goto done;
    uint32_t prior = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
    if (fxi_gyro_clip_id(prior) != fxi_gyro_clip_id(entry_clip) || (prior & GYRO_CLIP_SKIP)) goto done;
    /* A new recorder session may itself be the first observer of the old
     * take ending. Validate the entry before advancing that old clip. */
    uint32_t word = fxi_gyro_clip_observe(now);
    if (word & GYRO_CLIP_SKIP) goto done;
    GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(word) % GYRO_CLIPS];
    if (!(word & (GYRO_CLIP_HAS_PATH | GYRO_CLIP_HAS_SAMPLES))) {
        if (!now.session) goto done;
        atomic_store_explicit(&slot->session, now.session, memory_order_relaxed);
    }
    uint32_t next = (ring->result_head + 1u) & ring->result_mask;
    uint64_t ticks = fw_ticks();
    if (!output || next == ring->result_tail || ticks == UINT64_MAX) {
        if (slot->result_lost != UINT32_MAX) ++slot->result_lost;
        goto done;
    }
    FxZ63GyroResultWire *row = ring->results + ring->result_head;
    memset(row, 0, sizeof(*row));
    row->kind = (uint8_t)kind;
    row->ticks = ticks;
    row->observed = atomic_load_explicit(&slot->samples, memory_order_relaxed);
    if (kind == 1u) result_mix(row, source, output, alternate);
    else result_eis(row, source, output);
    ring->result_head = next;
    ++slot->result_rows;
done:
    fxi_gyro_stream_give();
}
#endif
