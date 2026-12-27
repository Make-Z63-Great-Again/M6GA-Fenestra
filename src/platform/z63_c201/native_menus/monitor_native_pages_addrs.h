/* Verified Nikon Z6III C2.01 addresses and descriptor pins for the native
 * Monitor page (0x193), View Assist row (88 / 0x33D1), Blacklevel row
 * (29 / 0x3487), and option subpages 0x700B (VA) / 0x700C (BL).
 * All raw firmware hex addresses live solely in this header (R-ARCH-11).
 * Verified against original Z6III C2.01 firmware (base 0x40160000). */
#ifndef FENESTRA_Z63_MONITOR_NATIVE_PAGES_ADDRS_H
#define FENESTRA_Z63_MONITOR_NATIVE_PAGES_ADDRS_H

#include <stdint.h>

/* Page IDs and stock identity ((0x193 << 16) | group=2). */
#define Z63_MNP_MONITOR_PAGE_ID         UINT32_C(0x193)
#define Z63_MNP_VA_OPTION_PAGE_ID       UINT32_C(0x700B)
#define Z63_MNP_BL_OPTION_PAGE_ID       UINT32_C(0x700C)
#define Z63_MNP_MONITOR_IDENTITY        UINT32_C(0x01930002)

/* Stock Monitor page 0x193 metadata pins. */
#define Z63_MNP_MONITOR_PAGE_ADDR       UINT64_C(0xa0290c270)
#define Z63_MNP_MONITOR_DESC_ADDR       UINT64_C(0xa028c1f40)
#define Z63_MNP_MONITOR_DESC_FLAGS      UINT32_C(0x80001200)
#define Z63_MNP_MONITOR_HEADER_ADDR     UINT64_C(0x43b48558)
#define Z63_MNP_MONITOR_ROWS_ADDR       UINT64_C(0x43b486f0)
#define Z63_MNP_MONITOR_EVENTS_ADDR     UINT64_C(0x43b497a0)
#define Z63_MNP_MONITOR_CALLBACKS_ADDR  UINT64_C(0xa028f6cb0)
#define Z63_MNP_MONITOR_ROW29_EVENTS    UINT64_C(0x43b827e8)
#define Z63_MNP_MONITOR_ROW88_EVENTS    UINT64_C(0x43b8ca08)

/* The final Custom Settings group starts at physical row 75 (zero-based). */
#define Z63_MNP_GROUP_LOOKUP            UINT64_C(0x403fed44)
#define Z63_MNP_LAST_GROUP              6u
#define Z63_MNP_LAST_GROUP_FIRST        75u

/* Common native UI addresses (verified in EG firmware). */
#define Z63_MNP_NAV_EVENTS_ADDR         UINT64_C(0x43e5c558)
#define Z63_MNP_PAGE_CLOSE_CB           UINT64_C(0x403c32c8)

/* Window descriptor pointer offset used by monitor_page_active(). */
#define Z63_MNP_WINDOW_DESC_OFFSET      0x50u

/* Monitor row / event layout constants. */
#define Z63_MNP_MONITOR_STOCK_ROWS      97u
#define Z63_MNP_VIEW_ASSIST_ROW         88u
#define Z63_MNP_VIEW_ASSIST_ROW_ID      UINT32_C(0x33D1)
#define Z63_MNP_BL_ROW                  29u
#define Z63_MNP_BL_ROW_ID               UINT32_C(0x3487)
#define Z63_MNP_BL_EVENT_COUNT          23u

/* Event IDs. */
#define Z63_MNP_EV_TERMINAL             UINT32_C(0x3f2)
#define Z63_MNP_EV_BACK                 UINT32_C(0x2ab)
#define Z63_MNP_EV_STAY                 UINT32_C(0x712)
#define Z63_MNP_EV_SELECT_0             UINT32_C(0x2b3)
#define Z63_MNP_EV_SELECT_1             UINT32_C(0x2b8)
#define Z63_MNP_EV_SELECT_2             UINT32_C(0x2cc)
#define Z63_MNP_EV_SELECT_3             UINT32_C(0x2db)

/* Added option row ID bases (matching 57fe7261). */
#define Z63_MNP_OPT_ROW_BASE            UINT32_C(0x7e50)
#define Z63_MNP_TOGGLE_ROW_BASE         UINT32_C(0x7e60)

#endif
