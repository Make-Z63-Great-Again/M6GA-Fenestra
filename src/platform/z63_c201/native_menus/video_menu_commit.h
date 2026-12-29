/* Native video confirmation, called with the Menu3 registry locked. */
#ifndef FX_Z63_VIDEO_MENU_COMMIT_H
#define FX_Z63_VIDEO_MENU_COMMIT_H
#include "menu3_internal.h"
#include "video_native_pages_addrs.h"
#include "../module_services/rewrite_port.h"
#pragma weak fx_z63_video_menu_grade

static inline uint32_t video_first_option(uint32_t g, uint32_t p, uint32_t key, uint32_t oid)
{
    if (g != Z63_VN_MENU_GROUP || p != Z63_VN_PAGE_FILE) return 0u;
    if (key == Z63_VN_M3_GROUP_SINGLE) return Z63_VN_FILE_SINGLE_ID;
    if (key == Z63_VN_M3_GROUP_GRADES && oid == Z63_VN_STOCK_PR_HQ) {
        for (uint32_t i = 0u; i < 3u; ++i)
            if (fxi_m3_find_excl(FX_Z63_MENU3_MUTEX_OPTION, g, p, key, Z63_VN_FILE_EXTRA_BASE + i))
                return Z63_VN_FILE_EXTRA_BASE + i;
        return 0u;
    }
    if (key == Z63_VN_M3_GROUP_RATES &&
        (oid == Z63_VN_STOCK_HV10 || oid == Z63_VN_STOCK_HV8 || oid == 0x30f8u || oid == 0x30f9u))
        return Z63_VN_RATE_BASE;
    return 0u;
}

/* The grade and its checkmark must be committed before the next encoder
 * request. The queued notification drives persistence on newer modules. */
static inline int commit_video_grade(uint32_t g, uint32_t p, uint32_t key, uint32_t oid, int stock,
                                     uint32_t first, const FxZ63Menu3GradePick *ticket)
{
    if (g != Z63_VN_MENU_GROUP || p != Z63_VN_PAGE_FILE || key != Z63_VN_M3_GROUP_GRADES ||
        !fx_z63_video_menu_grade) return 1;
    if (stock ? oid != Z63_VN_STOCK_PR_HQ :
        (oid < Z63_VN_FILE_EXTRA_BASE || oid >= Z63_VN_FILE_EXTRA_BASE + 3u)) return 1;
    M3Slot *pick = fxi_m3_find_excl(FX_Z63_MENU3_MUTEX_OPTION, g, p, key,
                                    stock ? first : oid);
    uint32_t grade = stock ? 0u : oid - Z63_VN_FILE_EXTRA_BASE + 1u;
    if (ticket)
        return pick && ticket->commit ?
            ticket->commit(pick->owner, pick->generation, grade, ticket) : FX_VIDEO_MENU_REFUSED;
    return pick ? fx_z63_video_menu_grade(pick->owner, pick->generation, grade) : FX_VIDEO_MENU_EVENT;
}
#endif
