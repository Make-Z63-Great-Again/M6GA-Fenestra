#ifndef Z63_MENU2_REFRESH_H
#define Z63_MENU2_REFRESH_H

enum { REFRESH_SLOTS = Z63_NATIVE_PAGE_COUNT + Z63_DYNAMIC_PAGE_MAX };
/* My Menu borrows the donor vtable with its own receiver. Use the existing
 * projection storage, and only run clone bookkeeping on the donor itself. */
static __attribute__((used)) uintptr_t refresh_target(FxNativePage *page, unsigned slot) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    Z63ProjectedPage *p = fs ? projected(fs, (int)slot) : 0;
    if (!p || !page) return 0;
    return page == &p->page ? (uintptr_t)native_refresh : p->original_refresh;
}

#define REFRESH_SLOT_LIST(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) \
                             X(10) X(11) X(12) X(13) X(14) X(15) X(16) X(17) X(18) X(19)
_Static_assert(REFRESH_SLOTS == 20, "provide one refresh entry per projection slot");
#if defined(__aarch64__) && defined(FX_FREESTANDING)
/* Keep the stock integer arguments and incoming stack intact across lookup. */
static __attribute__((naked, used)) void refresh_dispatch(void) {
    __asm__("stp x0, x1, [sp, #-80]!\n"
            "stp x2, x3, [sp, #16]\n"
            "stp x4, x5, [sp, #32]\n"
            "stp x6, x7, [sp, #48]\n"
            "stp x8, x30, [sp, #64]\n"
            "mov w1, w16\n"
            "bl refresh_target\n"
            "mov x17, x0\n"
            "ldp x8, x30, [sp, #64]\n"
            "ldp x6, x7, [sp, #48]\n"
            "ldp x4, x5, [sp, #32]\n"
            "ldp x2, x3, [sp, #16]\n"
            "ldp x0, x1, [sp], #80\n"
            "cbz x17, 1f\n"
            "br x17\n"
            "1: mov x0, xzr\n"
            "ret");
}
#define REFRESH_ENTRY(n) \
    static __attribute__((naked)) uint64_t refresh_##n(FxNativePage *page) { \
        __asm__("mov w16, #" #n "\nb refresh_dispatch"); \
    }
#else
#define REFRESH_ENTRY(n) \
    static uint64_t refresh_##n(FxNativePage *page) { \
        uintptr_t fn = refresh_target(page, n); \
        return fn ? ((uint64_t (*)(FxNativePage *))fn)(page) : 0u; \
    }
#endif
REFRESH_SLOT_LIST(REFRESH_ENTRY)
static uintptr_t refresh_callback(unsigned slot) {
#define REFRESH_CASE(n) case n: return (uintptr_t)refresh_##n;
    switch (slot) { REFRESH_SLOT_LIST(REFRESH_CASE) default: return 0u; }
#undef REFRESH_CASE
}
#undef REFRESH_ENTRY
#undef REFRESH_SLOT_LIST
#endif
