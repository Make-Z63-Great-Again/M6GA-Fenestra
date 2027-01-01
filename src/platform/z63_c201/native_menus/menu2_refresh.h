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
/* The caller can supply register and stack arguments even on a borrowed
 * page. Keep the frame record immediately below the incoming stack, and
 * describe the argument spill area once for both sides of the lookup. */
#define REFRESH_ARGS(pair, single) \
    pair " x0, x1, [sp]\n"       \
    pair " x2, x3, [sp, #16]\n"  \
    pair " x4, x5, [sp, #32]\n"  \
    pair " x6, x7, [sp, #48]\n"  \
    single " x8, [sp, #64]\n"
static __attribute__((naked, used)) uint64_t refresh_dispatch(FxNativePage *page) {
    __asm__(
        "sub sp, sp, #96\n"
        "stp x29, x30, [sp, #80]\n"
        "add x29, sp, #80\n"
        REFRESH_ARGS("stp", "str")
        "mov w1, w16\n"
        "bl refresh_target\n"
        "mov x16, x0\n"
        REFRESH_ARGS("ldp", "ldr")
        "ldp x29, x30, [sp, #80]\n"
        "add sp, sp, #96\n"
        "cbz x16, 1f\n"
        "br x16\n"
        "1: mov x0, xzr\n"
        "ret");
}
#undef REFRESH_ARGS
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
