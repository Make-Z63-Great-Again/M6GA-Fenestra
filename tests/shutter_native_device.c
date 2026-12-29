#include "firmware.h"
#include "fenestra_native_menu.h"
#include "ms_addrs.h"
#include <assert.h>

extern FxNativeRow stock_rows[5];
extern void *lookup(uint32_t group, uint32_t id);

static uintptr_t row[14], cache[17];
static void *row_get(void *menu, uint32_t idx) {
    assert(menu && idx == 5u);
    row[0x68 / 8] = (uintptr_t)cache;
    return row;
}
static void noop(void *p) { (void)p; }
static void mark(void *p, uint32_t i, uint32_t v) { (void)p; (void)i; (void)v; }
static uint32_t prepare(void *p, uint32_t i, uint32_t v) { mark(p, i, v); return 0; }

/* Exercise the device-side publisher instead of the host's always-installed stub. */
#undef Z63_GRID_STOCK_MENU
#define Z63_GRID_STOCK_MENU lookup
#undef Z63_SHUTTER_TYPE_ROWS
#define Z63_SHUTTER_TYPE_ROWS ((uintptr_t)stock_rows)
#undef Z63_SHUTTER_TYPE_POPULATE
#define Z63_SHUTTER_TYPE_POPULATE ((uintptr_t)noop)
#undef Z63_GRID_STOCK_ROW_GET
#define Z63_GRID_STOCK_ROW_GET row_get
#undef Z63_GRID_STOCK_ROW_SET_FLAG
#define Z63_GRID_STOCK_ROW_SET_FLAG mark
#undef Z63_GRID_STOCK_SET_CHECK
#define Z63_GRID_STOCK_SET_CHECK mark
#undef Z63_GRID_STOCK_TEXT_PREP
#define Z63_GRID_STOCK_TEXT_PREP prepare
#undef Z63_GRID_STOCK_TEXT_INIT
#define Z63_GRID_STOCK_TEXT_INIT noop
#ifndef __aarch64__
#define __aarch64__ 1
#endif
#define FX_FREESTANDING 1
#include "shutter_sound.c"

uintptr_t stock_populate(void) { return Z63_SHUTTER_TYPE_POPULATE; }
void check_label(FxNativePage *page, const char *name) {
    cache[0x28 / 8] = 0;
    ((void (*)(void *))((uintptr_t *)page->callbacks)[0])(page);
    const uint16_t *text = (const uint16_t *)cache[0x28 / 8];
    assert(text);
    while (*name) assert(*text++ == (uint16_t)*name++);
    assert(!*text);
}
