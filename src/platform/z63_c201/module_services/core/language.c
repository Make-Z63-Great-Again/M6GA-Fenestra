#include "language.h"
#include "fenestra_memory.h"

_Atomic uint32_t fx_lang_unlock_active;

static const uint32_t pairs[5][2] = {
    {0x1au, 8u}, {0x1au, 8u}, {0x1bu, 9u}, {0x04u, 1u}, {0x1du, 0u}
};

static struct {
    uint32_t preset;
    uint32_t orig_prop;
    uint32_t orig_locale;
    int saved;
} s = {.preset = LANG_PRESET_OFF};

static void fill_status(LanguageStatus *st, uint32_t reason)
{
    uint32_t prop = 0u, loc = 0u;
    (void)fx_language_read_ram(&prop, &loc);
    st->preset = s.preset;
    st->unlocked = atomic_load_explicit(&fx_lang_unlock_active, memory_order_acquire) ? 1u : 0u;
    st->reason = reason;
    st->prop = prop;
    st->locale = loc;
    st->reserved = 0u;
}

static FxResult restore_locale(void)
{
    atomic_store_explicit(&fx_lang_unlock_active, 0u, memory_order_release);
    if (s.saved) {
        if (!fx_language_write_ram(s.orig_prop, s.orig_locale)) return FX_INTEGRITY;
        s.saved = 0;
    }
    s.preset = LANG_PRESET_OFF;
    fx_language_refresh();
    return FX_OK;
}

static FxResult apply_pair(uint32_t prop, uint32_t locale, uint32_t preset)
{
    uint32_t cur_prop = 0u, cur_loc = 0u;
    if (!fx_language_read_ram(&cur_prop, &cur_loc)) return FX_INTEGRITY;
    if (!s.saved) {
        s.orig_prop = cur_prop;
        s.orig_locale = cur_loc;
        s.saved = 1;
    }
    if (!fx_language_write_ram(prop, locale)) return FX_INTEGRITY;
    atomic_store_explicit(&fx_lang_unlock_active, 1u, memory_order_release);
    s.preset = preset;
    fx_language_refresh();
    return FX_OK;
}

FxResult fx_language_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    const uint32_t reason = fx_language_place();
    if (op == LANG_STATUS) {
        if (q->bytes) return FX_ARGUMENT;
    } else if (op == LANG_RESTORE) {
        if (q->bytes) return FX_ARGUMENT;
        if (reason != LANG_READY) return FX_STATE;
        const FxResult r = restore_locale();
        if (r != FX_OK) return r;
    } else if (op == LANG_SET) {
        LanguageSet set;
        if (q->bytes != sizeof(set)) return FX_ARGUMENT;
        memcpy(&set, q->data, sizeof(set));
        if (set.reserved || (set.preset > LANG_PRESET_UNLOCK_ONLY && set.preset != LANG_PRESET_OFF))
            return FX_ARGUMENT;
        if (reason != LANG_READY) return FX_STATE;
        if (set.preset == LANG_PRESET_OFF) {
            const FxResult r = restore_locale();
            if (r != FX_OK) return r;
        } else if (set.preset == LANG_PRESET_UNLOCK_ONLY) {
            if (s.saved) {
                if (!fx_language_write_ram(s.orig_prop, s.orig_locale)) return FX_INTEGRITY;
                s.saved = 0;
            }
            atomic_store_explicit(&fx_lang_unlock_active, 1u, memory_order_release);
            s.preset = LANG_PRESET_UNLOCK_ONLY;
            fx_language_refresh();
        } else {
            const FxResult r = apply_pair(pairs[set.preset][0], pairs[set.preset][1], set.preset);
            if (r != FX_OK) return r;
        }
    } else if (op == LANG_SET_CUSTOM) {
        LanguageCustom custom;
        if (q->bytes != sizeof(custom)) return FX_ARGUMENT;
        memcpy(&custom, q->data, sizeof(custom));
        if (custom.prop > 0x3fu || custom.locale > 0x3fu) return FX_ARGUMENT;
        if (reason != LANG_READY) return FX_STATE;
        const FxResult r = apply_pair(custom.prop, custom.locale, LANG_PRESET_CUSTOM);
        if (r != FX_OK) return r;
    } else {
        return FX_ARGUMENT;
    }
    LanguageStatus st;
    fill_status(&st, reason);
    memcpy(a->data, &st, sizeof(st));
    a->bytes = (uint32_t)sizeof(st);
    return FX_OK;
}

void fx_language_stop(void)
{
    atomic_store_explicit(&fx_lang_unlock_active, 0u, memory_order_release);
    if (s.saved) {
        if (fx_language_place() == LANG_READY) {
            (void)fx_language_write_ram(s.orig_prop, s.orig_locale);
            fx_language_refresh();
        }
        s.saved = 0;
    }
    s.preset = LANG_PRESET_OFF;
}
