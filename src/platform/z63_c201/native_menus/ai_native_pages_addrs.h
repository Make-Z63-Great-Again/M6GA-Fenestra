/* Verified Nikon Z6III C2.01 addresses and menu constants for native AI model
 * pages (0x92 photo AF subject, 0x266 photo i-menu, 0x169/0x16A video AF).
 * All raw firmware hex addresses live strictly in this camera-private header
 * so R-ARCH-11 sees zero raw firmware addresses inside ai_native_pages.c.
 *
 * Preimage verification against original Z6III C2.01 firmware
 * (base 0x40160000, size 88,830,367 bytes, DATA_VA 0xA02808000 -> 0x5095000):
 *   - 0x4061dc30+0x70  (af.photo_cb)   MATCH
 *   - 0x40539700+0x44  (af.imenu_cb)   MATCH
 *   - 0x4059ced4+0x70  (af.video_cb)   MATCH
 *   - 0x403c32c8+0x60  (ipu.back_cb)   MATCH
 *   - All 23 AF page/desc/header/rows/events/handlers windows MATCH
 *   - Zero overlap with targets/z63-c201-module-services.json (236 routes)
 */
#ifndef FENESTRA_Z63_AI_NATIVE_PAGES_ADDRS_H
#define FENESTRA_Z63_AI_NATIVE_PAGES_ADDRS_H

#include <stdint.h>

#define AI_NAT_U64(x) UINT64_C(x)
#define AI_NAT_U32(x) UINT32_C(x)

/* Native AF subject-detection page IDs (group 2) */
#define Z63_AI_NATIVE_PAGE_PHOTO_AF     AI_NAT_U32(0x92)
#define Z63_AI_NATIVE_PAGE_IMENU_AF     AI_NAT_U32(0x266)
#define Z63_AI_NATIVE_PAGE_VIDEO_169    AI_NAT_U32(0x169)
#define Z63_AI_NATIVE_PAGE_VIDEO_16A    AI_NAT_U32(0x16A)

/* Extension page ID for AI model version picker.
 * NOTE: Historical 0x7010 collides with Z63_PAGE_CAT_PHOTO in z63_features.h.
 * 0x702A sits in the unused [0x7019..0x7049] gap before FX_NATIVE_MANAGER_PAGE_BASE. */
#define Z63_AI_NATIVE_MODEL_PAGE        AI_NAT_U32(0x702A)

/* Menu group & native event/control constants */
#define Z63_AI_NATIVE_MENU_GROUP        AI_NAT_U32(2)
#define Z63_AI_NATIVE_EVENT_BACK        AI_NAT_U32(0x2AB)
#define Z63_AI_NATIVE_EVENT_SELECT_OK   AI_NAT_U32(0x2B3)
#define Z63_AI_NATIVE_EVENT_SELECT_ALT  AI_NAT_U32(0x2B8)
#define Z63_AI_NATIVE_EVENT_SELECT_RGHT AI_NAT_U32(0x2CC)
#define Z63_AI_NATIVE_EVENT_SELECT_MENU AI_NAT_U32(0x2DB)
#define Z63_AI_NATIVE_EVENT_TERMINAL    AI_NAT_U32(0x3F2)
#define Z63_AI_NATIVE_NEXT_STAY         AI_NAT_U64(0x712)
#define Z63_AI_NATIVE_NEXT_BACK_HIST    AI_NAT_U64(0x713)

/* Row & descriptor flags */
#define Z63_AI_NATIVE_ROW_CLR_MASK      AI_NAT_U32(0x221D)
#define Z63_AI_NATIVE_ROW_SUBMENU_BIT   AI_NAT_U32(0x0040)
#define Z63_AI_NATIVE_MODEL_CLR_MASK    AI_NAT_U32(0x225D)
#define Z63_AI_NATIVE_NO_ICON           AI_NAT_U32(0xFFFF)

/* Stock C2.01 page / descriptor / header / rows / events / callback VAs */
#define Z63_AI_NAT_PHOTO_PAGE_VA        AI_NAT_U64(0x0A02906210)
#define Z63_AI_NAT_PHOTO_DESC_VA        AI_NAT_U64(0x0A028DA590)
#define Z63_AI_NAT_PHOTO_DESC_FLAGS     AI_NAT_U32(0x80001000)
#define Z63_AI_NAT_PHOTO_HEADER_VA      AI_NAT_U64(0x43EC97A8)
#define Z63_AI_NAT_PHOTO_ROWS_VA        AI_NAT_U64(0x43EC98B8)
#define Z63_AI_NAT_PHOTO_EVENTS_VA      AI_NAT_U64(0x43EC99F0)
#define Z63_AI_NAT_PHOTO_STOCK_CB       AI_NAT_U64(0x4061DC30)

#define Z63_AI_NAT_IMENU_PAGE_VA        AI_NAT_U64(0x0A02911190)
#define Z63_AI_NAT_IMENU_DESC_VA        AI_NAT_U64(0x0A028C6130)
#define Z63_AI_NAT_IMENU_DESC_FLAGS     AI_NAT_U32(0x80001030)
#define Z63_AI_NAT_IMENU_HEADER_VA      AI_NAT_U64(0x43B785F8)
#define Z63_AI_NAT_IMENU_ROWS_VA        AI_NAT_U64(0x43B78790)
#define Z63_AI_NAT_IMENU_EVENTS_VA      AI_NAT_U64(0x43B788C8)
#define Z63_AI_NAT_IMENU_STOCK_CB       AI_NAT_U64(0x40539700)

#define Z63_AI_NAT_V169_PAGE_VA         AI_NAT_U64(0x0A0290B2B0)
#define Z63_AI_NAT_V169_DESC_VA         AI_NAT_U64(0x0A028CCBC0)
#define Z63_AI_NAT_V169_DESC_FLAGS      AI_NAT_U32(0x80001000)
#define Z63_AI_NAT_V169_HEADER_VA       AI_NAT_U64(0x43CCF6C0)
#define Z63_AI_NAT_V169_ROWS_VA         AI_NAT_U64(0x43CCF7D0)
#define Z63_AI_NAT_V169_EVENTS_VA       AI_NAT_U64(0x43CCF828)

#define Z63_AI_NAT_V16A_PAGE_VA         AI_NAT_U64(0x0A0290B310)
#define Z63_AI_NAT_V16A_DESC_VA         AI_NAT_U64(0x0A028CCC10)
#define Z63_AI_NAT_V16A_DESC_FLAGS      AI_NAT_U32(0x80001000)
#define Z63_AI_NAT_V16A_HEADER_VA       AI_NAT_U64(0x43CCF838)
#define Z63_AI_NAT_V16A_ROWS_VA         AI_NAT_U64(0x43CCF98C)
#define Z63_AI_NAT_V16A_EVENTS_VA       AI_NAT_U64(0x43CCFAC0)

#define Z63_AI_NAT_VIDEO_STOCK_CB       AI_NAT_U64(0x4059CED4)
#define Z63_AI_NAT_BACK_CB              AI_NAT_U64(0x403C32C8)

/* Stock row counts & identifiers */
#define Z63_AI_NAT_SUBJECT_ROWS         AI_NAT_U32(7)
#define Z63_AI_NAT_VIDEO169_ROWS        AI_NAT_U32(2)
#define Z63_AI_NAT_EVENT_MAX            AI_NAT_U32(20)
#define Z63_AI_NAT_ROWS_MAX             AI_NAT_U32(8)
#define Z63_AI_NAT_HEADER_BYTES         AI_NAT_U32(272)
#define Z63_AI_NAT_HEADER_TITLE_OFF     AI_NAT_U32(68)

/* Extension row IDs (non-colliding with af_overlay 0x7f89..0x7f8a and z63_features 0x7e01..0x7f13) */
#define Z63_AI_NAT_ROW_ID               AI_NAT_U32(0x7F80)
#define Z63_AI_NAT_ROW_BASE             AI_NAT_U32(0x7F81)

/* Default text IDs matching historical ai_menu.h (wire into z63_menu_text.c or text hook) */
#define Z63_AI_NAT_TEXT_ROW             AI_NAT_U32(3359)
#define Z63_AI_NAT_TEXT_TITLE           AI_NAT_U32(3360)
#define Z63_AI_NAT_TEXT_STOCK           AI_NAT_U32(3361)
#define Z63_AI_NAT_TEXT_OPT             AI_NAT_U32(3362)
#define Z63_AI_NAT_TEXT_BIRD_V2         AI_NAT_U32(3363)
#define Z63_AI_NAT_TEXT_BIRD_V3         AI_NAT_U32(3364)
#define Z63_AI_NAT_TEXT_BIRD_V3_CAL     AI_NAT_U32(3365)
#define Z63_AI_NAT_TEXT_BIRD_V4         AI_NAT_U32(3366)
#define Z63_AI_NAT_TEXT_BACK            AI_NAT_U32(3367)

/* Stock text & row IDs verified against original Z6III C2.01 firmware */
#define Z63_AI_NAT_SUBJ_TXT_0           AI_NAT_U32(1796)
#define Z63_AI_NAT_SUBJ_TXT_1           AI_NAT_U32(1797)
#define Z63_AI_NAT_SUBJ_TXT_2           AI_NAT_U32(1798)
#define Z63_AI_NAT_SUBJ_TXT_3           AI_NAT_U32(2180)
#define Z63_AI_NAT_SUBJ_TXT_4           AI_NAT_U32(1799)
#define Z63_AI_NAT_SUBJ_TXT_5           AI_NAT_U32(2181)
#define Z63_AI_NAT_SUBJ_TXT_6           AI_NAT_U32(1800)

#define Z63_AI_NAT_V169_TXT_0           AI_NAT_U32(1817)
#define Z63_AI_NAT_V169_TXT_1           AI_NAT_U32(1818)
#define Z63_AI_NAT_V169_RID_0           AI_NAT_U32(0x316F)
#define Z63_AI_NAT_V169_RID_1           AI_NAT_U32(0x3170)

#define Z63_AI_NAT_PHOTO_RID_0          AI_NAT_U32(0x2D7F)
#define Z63_AI_NAT_PHOTO_RID_1          AI_NAT_U32(0x2D80)
#define Z63_AI_NAT_PHOTO_RID_2          AI_NAT_U32(0x2D81)
#define Z63_AI_NAT_PHOTO_RID_3          AI_NAT_U32(0x2E75)
#define Z63_AI_NAT_PHOTO_RID_4          AI_NAT_U32(0x2D82)
#define Z63_AI_NAT_PHOTO_RID_5          AI_NAT_U32(0x2E76)
#define Z63_AI_NAT_PHOTO_RID_6          AI_NAT_U32(0x2D83)

#define Z63_AI_NAT_IMENU_RID_0          AI_NAT_U32(0x355A)
#define Z63_AI_NAT_IMENU_RID_1          AI_NAT_U32(0x355B)
#define Z63_AI_NAT_IMENU_RID_2          AI_NAT_U32(0x355C)
#define Z63_AI_NAT_IMENU_RID_3          AI_NAT_U32(0x355D)
#define Z63_AI_NAT_IMENU_RID_4          AI_NAT_U32(0x355E)
#define Z63_AI_NAT_IMENU_RID_5          AI_NAT_U32(0x355F)
#define Z63_AI_NAT_IMENU_RID_6          AI_NAT_U32(0x3560)

#define Z63_AI_NAT_V16A_RID_0           AI_NAT_U32(0x3169)
#define Z63_AI_NAT_V16A_RID_1           AI_NAT_U32(0x316A)
#define Z63_AI_NAT_V16A_RID_2           AI_NAT_U32(0x316B)
#define Z63_AI_NAT_V16A_RID_3           AI_NAT_U32(0x31E3)
#define Z63_AI_NAT_V16A_RID_4           AI_NAT_U32(0x316C)
#define Z63_AI_NAT_V16A_RID_5           AI_NAT_U32(0x31E4)
#define Z63_AI_NAT_V16A_RID_6           AI_NAT_U32(0x316D)

#endif /* FENESTRA_Z63_AI_NATIVE_PAGES_ADDRS_H */
