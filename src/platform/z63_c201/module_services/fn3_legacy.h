/* Local layout fixtures only. Input-route builds reject these operations. */
#ifndef FX_Z63_FN3_LEGACY_H
#define FX_Z63_FN3_LEGACY_H

#if FN3_HAS_SITES
static int ops_boot_aborted(void)
{
    if (s_fn3_ops_set && s_fn3_ops.boot_aborted)
        return s_fn3_ops.boot_aborted(s_fn3_ops.ctx) != 0;
    return 0;
}
#endif

static int store_word_ok(uint64_t va, uint32_t value)
{
#if FN3_HAS_SITES
    for (uint32_t i = 0u; i < FN3_COUNT(fn3_page_words); ++i) {
        if (fn3_page_words[i].va == va)
            return value == fn3_page_words[i].stock || value == fn3_page_words[i].target;
    }
    return 0;
#else
    (void)va;
    (void)value;
    return 0;
#endif
}

static int code_range_ok(uint64_t va, uint32_t bytes)
{
#if FN3_HAS_SITES
    for (uint32_t i = 0u; i < FN3_COUNT(fn3_blobs); ++i) {
        if (va >= fn3_blobs[i].va && bytes <= fn3_blobs[i].bytes &&
            va - fn3_blobs[i].va <= fn3_blobs[i].bytes - bytes)
            return 1;
    }
    return 0;
#else
    (void)va;
    (void)bytes;
    return 0;
#endif
}

static int patch_ok(const FxZ63Fn3Patch *patch)
{
#if FN3_HAS_SITES
    for (uint32_t i = 0u; i < FN3_COUNT(fn3_sites); ++i) {
        const FxZ63Fn3Site *site = &fn3_sites[i];
        if (site->va == patch->va) {
            return (patch->expected == site->stock && patch->target == site->target) ||
                (patch->expected == site->target && patch->target == site->stock);
        }
    }
    return 0;
#else
    (void)patch;
    return 0;
#endif
}

#endif
