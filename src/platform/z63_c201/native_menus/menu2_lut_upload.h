#ifndef Z63_MENU2_LUT_UPLOAD_H
#define Z63_MENU2_LUT_UPLOAD_H

/* LUT lists arrive over several worker ticks. Keep the previous labels and
 * their indices live until the last chunk, including on interrupted reloads.
 * Publish in place because the native UI may retain pointers to label rows. */
struct Z63LutUpload {
    uint32_t total, selected, next;
    uint16_t labels[FX_Z63_MENU2_LIST_MAX][FX_Z63_MENU2_LIST_LABEL_UTF16];
};

static FxResult lut_chunk(FxZ63Menu2Slot *sl, FxZ63Menu2ListChunk *chunk, int *changed) {
    if (!chunk->count || chunk->selected >= chunk->total) return FX_ARGUMENT;
    struct Z63LutUpload *pending = sl->lut_upload;
    if (!chunk->offset && chunk->count == chunk->total) {
        if (pending) pending->next = 0u;
        *changed = z63_m2_set_list_chunk(sl, chunk);
        sl->value = chunk->selected;
        return FX_OK;
    }
    if (!chunk->offset) {
        if (!pending) {
            pending = fx_port_allocate(sizeof(*pending));
            if (!pending) return FX_BUDGET;
            sl->lut_upload = pending;
        }
        pending->total = chunk->total;
        pending->selected = chunk->selected;
        pending->next = 0u;
    }
    if (!pending || pending->next != chunk->offset || pending->total != chunk->total ||
        pending->selected != chunk->selected) return FX_ARGUMENT;
    for (uint32_t i = 0; i < chunk->count; ++i) {
        uint16_t *dst = pending->labels[pending->next++];
        uint32_t n = 0u;
        while (n + 1u < FX_Z63_MENU2_LIST_LABEL_UTF16 && chunk->labels[i][n]) ++n;
        memcpy(dst, chunk->labels[i], n * sizeof(*dst));
        memset(dst + n, 0, sizeof(pending->labels[0]) - n * sizeof(*dst));
    }
    if (pending->next == pending->total) {
        uint32_t bytes = pending->total * (uint32_t)sizeof(pending->labels[0]);
        *changed = sl->list_total != pending->total ||
                   memcmp(sl->list_labels, pending->labels, bytes);
        if (*changed) memcpy(sl->list_labels, pending->labels, bytes);
        sl->list_total = pending->total;
        sl->value = sl->list_selected = pending->selected;
        pending->next = 0u;
    }
    return FX_OK;
}

static void invalidate_lut_indices(FxZ63Menu2State *m, FxZ63Menu2Slot *sl) {
    sl->event_count = sl->event_head = 0u;
    if (!m->list_m3_handle && sl == &m->slots[m->list_slot_idx])
        atomic_store(&m->lut_unpainted, 1u);
}

static void reset_list(FxZ63FeatureState *fs, FxZ63Menu2Slot *sl) {
    if (!z63_lut_list(sl)) {
        clear_list(fs, sl);
        return;
    }
    /* Native widgets retain label pointers until redraw. Reuse the allocation
     * until unregister, but cancel any in-flight upload on either clear API. */
    if (sl->lut_upload) sl->lut_upload->next = 0u;
    invalidate_lut_indices(&fs->menu2, sl);
    if (!sl->list_total) return;
    sl->list_total = sl->list_confirmed = 0u;
    sl->value = sl->list_selected = FX_Z63_MENU2_LIST_NO_SELECTION;
    atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
}

static FxResult menu2_list_set(FxZ63FeatureState *fs, uint64_t token, const FxServiceRequest *q) {
    if (q->bytes != sizeof(FxZ63Menu2ListChunk)) return FX_ARGUMENT;
    FxZ63Menu2ListChunk chunk;
    memcpy(&chunk, q->data, sizeof(chunk));
    if (chunk.reserved || chunk.total > FX_Z63_MENU2_LIST_MAX ||
        chunk.count > FX_Z63_MENU2_LIST_CHUNK ||
        chunk.offset > chunk.total || chunk.count > chunk.total - chunk.offset)
        return FX_ARGUMENT;
    if (!menu2_lock(&fs->menu2, 200u)) return FX_BUSY;
    FxZ63Menu2Slot *sl = owned_slot(fs, chunk.handle, token);
    if (!sl) {
        menu2_unlock(&fs->menu2);
        return FX_STALE;
    }
    if (category(sl->place)) {
        menu2_unlock(&fs->menu2);
        return FX_ARGUMENT;
    }
    int pixel = z63_pixel_list_row(sl, fs->pixel_slot);
    if (pixel) sl->value = 0u;
    if (!chunk.total) {
        reset_list(fs, sl);
        menu2_unlock(&fs->menu2);
        return FX_OK;
    }
    if (!sl->list_labels) {
        uint32_t bytes = FX_Z63_MENU2_LIST_MAX * FX_Z63_MENU2_LIST_LABEL_UTF16 * 2u;
        Z63DynamicPage *d = pixel ? retouch_page(fs) : 0;
        if (d) {
            sl->list_labels = d->pixel_labels;
            d->pixel_labels = 0;
        }
        if (!sl->list_labels) sl->list_labels = fx_port_allocate(bytes);
        if (!sl->list_labels) {
            menu2_unlock(&fs->menu2);
            return FX_BUDGET;
        }
        memset(sl->list_labels, 0, bytes);
    }
    /* A confirmed click wins over an older startup LIST_SET. */
    if (sl->list_confirmed && sl->list_selected < chunk.total) chunk.selected = sl->list_selected;
    uint32_t selected = sl->list_selected;
    int changed = 0;
    if (z63_lut_list(sl)) {
        FxResult result = lut_chunk(sl, &chunk, &changed);
        if (result != FX_OK) {
            menu2_unlock(&fs->menu2);
            return result;
        }
        if (changed) invalidate_lut_indices(&fs->menu2, sl);
    } else changed = z63_m2_set_list_chunk(sl, &chunk);
    if (changed || pixel || selected != sl->list_selected)
        atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
    menu2_unlock(&fs->menu2);
    return FX_OK;
}

#endif
