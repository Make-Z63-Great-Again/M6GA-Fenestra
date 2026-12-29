/* Native N-RAW quality page. IDs and ordering are specific to Z6III C2.01.
 * Do not interpret other mutex rows on the page as a codec selection. */
#ifndef FX_Z63_NRAW_MENU_COMMIT_H
#define FX_Z63_NRAW_MENU_COMMIT_H
#include "menu3_internal.h"
#include "../module_services/rewrite_port.h"
#pragma weak fx_z63_video_menu_nraw

#define Z63_NRAW_MENU_PAGE 0x119u
#define Z63_NRAW_MENU_KEY 1u
#define Z63_NRAW_MENU_HIGH 0x31b6u
#define Z63_NRAW_MENU_FINE 0x31e2u
#define Z63_NRAW_MENU_NORMAL 0x31b7u
#define Z63_NRAW_MENU_BASIC 0x31e3u

static inline int nraw_confirm_option(const M3Slot *s)
{
    if (!fx_z63_video_menu_nraw || s->group != 2u || s->page_id != Z63_NRAW_MENU_PAGE ||
        s->key0 != Z63_NRAW_MENU_KEY) return 1;
    if (s->key1 != Z63_NRAW_MENU_FINE && s->key1 != Z63_NRAW_MENU_BASIC) return 1;
    return fx_z63_video_menu_nraw(s->owner, s->generation, s->key1 == Z63_NRAW_MENU_FINE ? 2u : 4u);
}

static inline int nraw_confirm_stock(uint32_t g, uint32_t p, uint32_t oid)
{
    if (!fx_z63_video_menu_nraw || g != 2u || p != Z63_NRAW_MENU_PAGE ||
        (oid != Z63_NRAW_MENU_HIGH && oid != Z63_NRAW_MENU_NORMAL)) return 1;
    M3Slot *s = fxi_m3_find_excl(FX_Z63_MENU3_MUTEX_OPTION, g, p, Z63_NRAW_MENU_KEY, Z63_NRAW_MENU_FINE);
    if (!s) s = fxi_m3_find_excl(FX_Z63_MENU3_MUTEX_OPTION, g, p, Z63_NRAW_MENU_KEY, Z63_NRAW_MENU_BASIC);
    return s ? fx_z63_video_menu_nraw(s->owner, s->generation, oid == Z63_NRAW_MENU_HIGH ? 1u : 3u) : FX_VIDEO_MENU_EVENT;
}
#endif
