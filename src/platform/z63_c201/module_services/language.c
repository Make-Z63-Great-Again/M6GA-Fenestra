/* camera.system.language v1 on Nikon Z6III C2.01; service logic is src/services/language.c.
 *
 * Three verified C2.01 sites (RAM-only unlock, zero SNOR/Flash writes):
 *   0x405c6248  cbz w0, +0x14   (Setup -> Language populate)
 *   0x410e9abc  b.ne +0xc       (is_language_allowed)
 *   0x410ea3b4  b.ne +0x1c      (property 0x2001b00 init) */
#include "services.h"
#include "firmware.h"
#include "services/language.h"

#define MENU_SITE   UINT64_C(0x405c6248)
#define MENU_STOCK  UINT32_C(0x340000a0)
#define ALLOW_SITE  UINT64_C(0x410e9abc)
#define ALLOW_STOCK UINT32_C(0x54000061)
#define INIT_SITE   UINT64_C(0x410ea3b4)
#define INIT_STOCK  UINT32_C(0x540000e1)
#define PROP_ADDR   UINT64_C(0xa03f14210)
#define LOCALE_ADDR UINT64_C(0xa0305f8b0)

extern void fx_z63_lang_stock_refresh(void);

uint32_t fx_language_place(void)
{
    const uint32_t a = fw_route(MENU_SITE, MENU_STOCK);
    const uint32_t b = fw_route(ALLOW_SITE, ALLOW_STOCK);
    const uint32_t c = fw_route(INIT_SITE, INIT_STOCK);
    return a ? a : b ? b : c;
}

int fx_language_read_ram(uint32_t *prop, uint32_t *locale)
{
    if (!prop || !locale) return 0;
    const volatile uint8_t *p = fw_view(PROP_ADDR, 4u);
    const volatile uint8_t *l = fw_view(LOCALE_ADDR, 4u);
    if (!p || !l) return 0;
    *prop = *(const volatile uint32_t *)(const volatile void *)p;
    *locale = *(const volatile uint32_t *)(const volatile void *)l;
    return 1;
}

int fx_language_write_ram(uint32_t prop, uint32_t locale)
{
#if defined(__aarch64__)
    if (!fw_writable(PROP_ADDR, 4u) || !fw_writable(LOCALE_ADDR, 4u)) return 0;
    __atomic_store_n((volatile uint32_t *)(uintptr_t)PROP_ADDR, prop, __ATOMIC_RELEASE);
    __atomic_store_n((volatile uint32_t *)(uintptr_t)LOCALE_ADDR, locale, __ATOMIC_RELEASE);
    return 1;
#else
    const volatile uint8_t *p = fw_view(PROP_ADDR, 4u);
    const volatile uint8_t *l = fw_view(LOCALE_ADDR, 4u);
    if (!p || !l) return 0;
    *(volatile uint32_t *)(uintptr_t)p = prop;
    *(volatile uint32_t *)(uintptr_t)l = locale;
    return 1;
#endif
}

void fx_language_refresh(void)
{
    fx_z63_lang_stock_refresh();
}

const FxZ63ModuleService fx_z63_language_service = {.call = fx_language_call, .stop = fx_language_stop};
