/* Native video confirmation, called with the Menu3 registry locked. */
#ifndef FX_Z63_VIDEO_MENU_COMMIT_H
#define FX_Z63_VIDEO_MENU_COMMIT_H
#include "menu3_internal.h"
#include <stdatomic.h>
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

/* Non-reserved dispatch still commits under the registry lock. */
static inline int commit_video_grade(uint32_t g, uint32_t p, uint32_t key, uint32_t oid, int stock,
                                     uint32_t first)
{
    if (g != Z63_VN_MENU_GROUP || p != Z63_VN_PAGE_FILE || key != Z63_VN_M3_GROUP_GRADES ||
        !fx_z63_video_menu_grade) return 1;
    if (stock ? oid != Z63_VN_STOCK_PR_HQ :
        (oid < Z63_VN_FILE_EXTRA_BASE || oid >= Z63_VN_FILE_EXTRA_BASE + 3u)) return 1;
    M3Slot *pick = fxi_m3_find_excl(FX_Z63_MENU3_MUTEX_OPTION, g, p, key,
                                    stock ? first : oid);
    uint32_t grade = stock ? 0u : oid - Z63_VN_FILE_EXTRA_BASE + 1u;
    return pick ? fx_z63_video_menu_grade(pick->owner, pick->generation, grade) : FX_VIDEO_MENU_EVENT;
}

static inline int publish_mutex_locked(uint32_t g, uint32_t p, uint32_t gkey, uint32_t oid,
                                       int is_stock, uint32_t first, int committed, uint64_t token)
{
    int sent = 0;
    M3Slot *fallback = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->kind != FX_Z63_MENU3_MUTEX_OPTION ||
            s->group != g || s->page_id != p || s->key0 != gkey) continue;
        if (token && token != s->token) continue;
        if (committed == FX_VIDEO_MENU_COMMITTED) s->native_confirmed = 1u;
        if (is_stock) {
            if (first && s->key1 == first && s->visible && s->enabled && (token || fxi_m3_eval_conds_locked(s->cond)))
                fallback = s;
            if (s->active) {
                s->active = 0u;
                fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_STOCK_SELECT, g, p, oid,
                        (s->flags & FX_Z63_M3_FLAG_KEEP_GATE) ? 1u : 0u);
                ++sent;
            }
        } else if (s->key1 == oid) {
            s->active = 1u;
            fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_MUTEX_SELECT, g, p, oid, 1u);
            ++sent;
        } else s->active = 0u;
    }
    if (!sent && fallback) {
        fxi_m3_push_ev(fallback->token, fallback->handle, FX_Z63_M3_EV_STOCK_SELECT, g, p, oid,
                (fallback->flags & FX_Z63_M3_FLAG_KEEP_GATE) ? 1u : 0u);
        sent = 1;
    }
    return sent;
}

/* Only the video service ticket holder prepares a notice. All fields are
 * accessed under Menu3. Every new acquisition consumes a published notice
 * before it can read selections, poll events or prepare another choice. */
static struct { uint64_t token; uint32_t handle, option, grade; } grade_notice;
static _Atomic uint32_t grade_ready, grade_revoked;

static inline int prepare_grade_locked(uint32_t grade, FxZ63Menu3GradePick *ticket)
{
    if (grade > 3u) return -1;
    uint32_t option = grade ? Z63_VN_FILE_EXTRA_BASE + grade - 1u :
        video_first_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE, Z63_VN_M3_GROUP_GRADES, Z63_VN_STOCK_PR_HQ);
    if (!option) return 0;
    M3Slot *s = fxi_m3_find_excl(FX_Z63_MENU3_MUTEX_OPTION, Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                  Z63_VN_M3_GROUP_GRADES, option);
    if (!ticket) return s ? 1 : -1;
    if (!s || !s->token || !s->visible || !s->enabled || !fxi_m3_eval_conds_locked(s->cond)) return -1;
    ticket->owner = s->owner;
    ticket->generation = s->generation;
    ticket->grade = grade;
    grade_notice.token = s->token;
    grade_notice.handle = s->handle;
    grade_notice.option = option;
    grade_notice.grade = grade;
    atomic_store_explicit(&grade_revoked, 0u, memory_order_release);
    return 1;
}

static inline void flush_grade_locked(void)
{
    uint32_t rc = atomic_load_explicit(&grade_ready, memory_order_acquire);
    if (!rc) return;
    atomic_store_explicit(&grade_ready, 0u, memory_order_relaxed);
    if (atomic_load_explicit(&grade_revoked, memory_order_acquire)) return;
    M3Slot *s = fxi_m3_find_excl(FX_Z63_MENU3_MUTEX_OPTION, Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE,
                                  Z63_VN_M3_GROUP_GRADES, grade_notice.option);
    if (!s || s->token != grade_notice.token || s->handle != grade_notice.handle) return;
    uint32_t oid = grade_notice.grade ? grade_notice.option : Z63_VN_STOCK_PR_HQ;
    (void)publish_mutex_locked(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE, Z63_VN_M3_GROUP_GRADES,
                               oid, !grade_notice.grade, grade_notice.option, (int)rc, grade_notice.token);
}
#endif
