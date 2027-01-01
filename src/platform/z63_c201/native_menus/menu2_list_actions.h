#ifndef Z63_MENU2_LIST_ACTIONS_H
#define Z63_MENU2_LIST_ACTIONS_H

static uint32_t list_total_cur(FxZ63FeatureState *fs) {
    uint32_t total = 0u, sel = 0u;
    if (fs->menu2.list_m3_handle) {
        (void)fx_z63_read_list_meta(&fs->menu2, &total, &sel);
        return total;
    }
    return fs->menu2.slots[fs->menu2.list_slot_idx].list_total;
}

static uint32_t list_step(int delta) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs) return 1u;
    uint32_t pages = (list_total_cur(fs) + Z63_LIST_PAGE_ITEMS - 1u) / Z63_LIST_PAGE_ITEMS;
    if (!pages) return 1u;
    if (delta < 0 && fs->menu2.list_page > 0u) --fs->menu2.list_page;
    else if (delta > 0 && fs->menu2.list_page + 1u < pages) ++fs->menu2.list_page;
    fs->list_built = 0u;
    return 1u;
}

static uint32_t list_prev_action(void *p) { (void)p; return list_step(-1); }
static uint32_t list_next_action(void *p) { (void)p; return list_step(1); }

/* Under GUI exclusion only. Keep physical IDs, check storage and Back handlers
 * stable while the worker replaces a complete catalog. */
static uint32_t project_lut_list(FxZ63FeatureState *fs, uint32_t total, uint32_t selected) {
    FxNativePage *page = &fs->list_menu.page;
    uint32_t span = total <= FX_NATIVE_ROWS ? FX_NATIVE_ROWS : Z63_LIST_PAGE_ITEMS;
    uint32_t old = fs->lut_rows_bound;
    if (old && old != UINT8_MAX && total && old != total &&
        ((old > FX_NATIVE_ROWS) != (total > FX_NATIVE_ROWS) || fs->menu2.list_page * span >= total)) {
        uint32_t target = selected < total ? selected : total - 1u;
        fs->menu2.list_page = target / span;
        page->tail &= ~UINT64_C(0xffff);
        page->selected = (uint16_t)(target % span + (fs->menu2.list_page != 0u));
    }
    uint32_t start = fs->menu2.list_page * span;
    if (start >= total) start = fs->menu2.list_page = 0u;
    uint32_t end = start + span < total ? start + span : total;
    uint32_t count = total ? end - start + (start != 0u) + (end < total) : 1u;
    if (fx_native_page_row_index(page) >= count) {
        page->tail &= ~UINT64_C(0xffff);
        page->selected = (uint16_t)(count - 1u);
    }
    if (fs->lut_rows_bound != total || page->count != count) {
        const FxPortHal *hal = fx_port_hal();
        if (!fx_z63_slider_ram((const void *)(uintptr_t)page->unknown[2], 16u)) goto retry;
        for (uint32_t i = 0; i < FX_NATIVE_ROWS; ++i) {
            uint32_t item = start + i - (start != 0u);
            uint32_t text = Z63_TEXT_EMPTY;
            if (start && !i) text = Z63_TEXT_LIST_PREV;
            else if (item < end) text = Z63_TEXT_LIST_BASE + item;
            else if (item == end && end < total) text = Z63_TEXT_LIST_NEXT;
            fs->list_menu.rows[i].word[0] = text;
            if (fx_native_row_visibility(hal->ui.visibility, page, Z63_ROW_LIST_BASE + i, i < count) != FX_OK)
                goto retry;
        }
        if (fx_native_row_reflow(hal->ui.layout, page) != FX_OK || page->count != count) goto retry;
        fs->lut_rows_bound = (uint8_t)total;
    }
    fs->menu2.lut_retries = 0u;
    return selected >= start && selected < end ? selected - start + (start != 0u) : UINT32_MAX;
retry:
    atomic_store(&fs->menu2.lut_unpainted, 1u);
    if (fs->menu2.lut_retries < 8u) {
        ++fs->menu2.lut_retries;
        atomic_store(&fs->menu2.dirty, 1u);
    }
    return UINT32_MAX;
}

static void list_focus_sync(FxZ63FeatureState *fs, FxNativePage *page) {
    FxZ63Menu2State *m = &fs->menu2;
    uint32_t total = 0u, sel = 0u;
    if (m->list_m3_handle) {
        if (!fx_z63_read_list_meta(m, &total, &sel)) return;
    } else {
        int current = fx_port_hal()->ui.current_page() == page;
        if (atomic_exchange_explicit(&m->lock, 1u, memory_order_acquire)) {
            atomic_store_explicit(&m->dirty, 1u, memory_order_release);
            return;
        }
        const FxZ63Menu2Slot *sl = &m->slots[m->list_slot_idx];
        int lut = fs->list_built && z63_lut_list(sl) && current;
        total = m->list_parent ? sl->list_total : 0u;
        sel = sl->list_selected;
        /* Clear under the registry lock. A concurrent publication during GUI
         * work sets the flag again and must survive this paint. */
        if (lut) atomic_store(&m->lut_unpainted, 0u);
        menu2_unlock(m);
        if (lut) sel = project_lut_list(fs, total, sel);
    }
    fx_z63_mark_list_rows(fx_port_hal(), page, sel);
}

static uint32_t list_item_action(void *p) {
    (void)p;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    if (cur != &fs->list_menu.page || !fs->list_built) return 1u;
    uint32_t row_idx = fx_native_page_row_index(cur);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    if (!d || row_idx >= d->count) return 1u;
    uint32_t row_id = ((const FxNativeRow *)d->rows)[row_idx].word[6];
    if (row_id < Z63_ROW_LIST_BASE || row_id >= Z63_ROW_LIST_BASE + FX_Z63_MENU2_LIST_MAX)
        return 1u;
    uint32_t item = row_id - Z63_ROW_LIST_BASE;
    if (fs->menu2.list_m3_handle) {
        if (fs->menu2.list_parent && atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) &&
            fx_z63_m3_proj_list_pick && fx_z63_m3_proj_list_pick(fs->menu2.list_m3_handle, item))
            fx_port_refresh_page(s, (FxNativePage *)cur);
        return 1u;
    }
    if (atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) {
        menu_observe(0x200u);
        return 0u;
    }
    FxZ63Menu2Slot *sl = &fs->menu2.slots[fs->menu2.list_slot_idx];
    if (z63_lut_list(sl) && fs->list_menu.descriptor.count == FX_NATIVE_ROWS) {
        uint32_t text = fs->list_menu.rows[row_idx].word[0];
        if (atomic_load(&fs->menu2.lut_unpainted) || sl->list_total != fs->lut_rows_bound ||
            !fs->menu2.list_parent || !sl->in_use || !sl->enabled || !sl->visible) {
            menu2_unlock(&fs->menu2);
            return 0u;
        }
        if (text == Z63_TEXT_LIST_PREV || text == Z63_TEXT_LIST_NEXT) {
            if (text == Z63_TEXT_LIST_PREV) --fs->menu2.list_page;
            else ++fs->menu2.list_page;
            fs->lut_rows_bound = UINT8_MAX;
            fs->list_menu.page.tail &= ~UINT64_C(0xffff);
            fs->list_menu.page.selected = (uint16_t)(fs->menu2.list_page != 0u);
            atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
            menu2_unlock(&fs->menu2);
            return 1u;
        }
        item = text - Z63_TEXT_LIST_BASE;
    }
    int active = fs->menu2.list_parent && atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) &&
                 z63_list_commit(sl, item);
    if (active) {
        if (!z63_lut_list(sl)) sl->value = sl->list_selected = item;
        fx_z63_menu2_push_event_locked(sl, 1u, item);
    }
    /* The H.265 row event returns to its parent. Repainting the checked
     * child here would submit a stale list frame during that transition. */
    /* A LUT click is a request. Let LIST_SET repaint the confirmed checkmark. */
    int staying = active && sl->place != FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265 && !z63_lut_list(sl);
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    if (staying) fx_port_refresh_page(s, (FxNativePage *)cur);
    return 1u;
}

#endif
