#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "language.h"

uint32_t fx_language_place(void) {
    const uint32_t a = fw_route(Z63_LANG_MENU_SITE, Z63_LANG_MENU_STOCK);
    const uint32_t b = fw_route(Z63_LANG_ALLOW_SITE, Z63_LANG_ALLOW_STOCK);
    const uint32_t c = fw_route(Z63_LANG_INIT_SITE, Z63_LANG_INIT_STOCK);
    return a ? a : b ? b : c;
}

int fx_language_read_ram(uint32_t *prop, uint32_t *locale) {
    if (!prop || !locale) return 0;
    const volatile uint8_t *p = fw_view(Z63_LANG_PROP_ADDR, 4u);
    const volatile uint8_t *l = fw_view(Z63_LANG_LOCALE_ADDR, 4u);
    if (!p || !l) return 0;
    *prop = *(const volatile uint32_t *)(const volatile void *)p;
    *locale = *(const volatile uint32_t *)(const volatile void *)l;
    return 1;
}

int fx_language_write_ram(uint32_t prop, uint32_t locale) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!fw_writable(Z63_LANG_PROP_ADDR, 4u) || !fw_writable(Z63_LANG_LOCALE_ADDR, 4u)) return 0;
    __atomic_store_n((volatile uint32_t *)(uintptr_t)Z63_LANG_PROP_ADDR, prop, __ATOMIC_RELEASE);
    __atomic_store_n((volatile uint32_t *)(uintptr_t)Z63_LANG_LOCALE_ADDR, locale, __ATOMIC_RELEASE);
    return 1;
#else
    const volatile uint8_t *p = fw_view(Z63_LANG_PROP_ADDR, 4u);
    const volatile uint8_t *l = fw_view(Z63_LANG_LOCALE_ADDR, 4u);
    if (!p || !l) return 0;
    *(volatile uint32_t *)(uintptr_t)p = prop;
    *(volatile uint32_t *)(uintptr_t)l = locale;
    return 1;
#endif
}

void fx_language_refresh(void) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    ((void (*)(void))(uintptr_t)Z63_LANG_STOCK_REFRESH)();
#endif
}

const FxZ63ModuleService fx_z63_language_service = {.call = fx_language_call, .stop = fx_language_stop};
