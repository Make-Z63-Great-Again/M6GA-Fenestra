/* Verified Nikon Z6III C2.01 addresses & descriptor hashes for native video
 * menus (0x116 file type, 0x117 tone mode, and 0x10A row 0x31B5 reference).
 * All raw firmware hex addresses live solely in this header (R-ARCH-11). */
#ifndef FENESTRA_Z63_VIDEO_NATIVE_PAGES_ADDRS_H
#define FENESTRA_Z63_VIDEO_NATIVE_PAGES_ADDRS_H

#ifdef __ASSEMBLER__
#define VN_U64(x) x
#define VN_U32(x) x
#else
#include <stdint.h>
#define VN_U64(x) UINT64_C(x)
#define VN_U32(x) UINT32_C(x)
#endif

/* --- Menu group & page IDs --- */
#define Z63_VN_MENU_GROUP               VN_U32(2)
#define Z63_VN_PAGE_ROOT                VN_U32(0x10a)  /* Stock video menu holding row 0x31B5 */
#define Z63_VN_PAGE_FILE                VN_U32(0x116)  /* Video file type (ProRes/grades + R3D NE) */
#define Z63_VN_PAGE_TONE                VN_U32(0x117)  /* Tone mode (SDR/N-Log/Log3G10/S-Log3) */
#define Z63_VN_OWN_PAGE_DEFAULT         VN_U32(0x7014) /* Matches Z63_PAGE_OWN in z63_features.h */

/* --- Page identities --- */
#define Z63_VN_IDENT_ROOT               VN_U32(0x010a0002)
#define Z63_VN_IDENT_FILE               VN_U32(0x01160002)
#define Z63_VN_IDENT_TONE               VN_U32(0x01170002)

/* --- Stock row IDs & extra geometry slots --- */
#define Z63_VN_ROW_NRAW_STOCK           VN_U32(0x31b5) /* 0x10A row index 9 */
#define Z63_VN_ROW_ISO_STOCK            VN_U32(0x3006) /* 0x10A row index 19 */
#define Z63_VN_ROW_NRAW_INDEX           VN_U32(9)
#define Z63_VN_ROW_ISO_INDEX            VN_U32(19)
#define Z63_VN_ROOT_STOCK_ROWS          VN_U32(45)

#define Z63_VN_FILE_EXTRA_BASE          VN_U32(11821)  /* 3 grade rows: 11821..11823 */
#define Z63_VN_TONE_EXTRA_A             VN_U32(11824)  /* ProRes Log rows: 11824, 11825 */
#define Z63_VN_TONE_EXTRA_B             VN_U32(11826)  /* H.265 Log row 1 */
#define Z63_VN_TONE_EXTRA_B2            VN_U32(11828)  /* H.265 Log row 2 */
#define Z63_VN_STOCK_PR_HQ              VN_U32(0x31b9)
#define Z63_VN_STOCK_HV10               VN_U32(0x31ba)
#define Z63_VN_STOCK_HV8                VN_U32(0x31bb)
#define Z63_VN_STOCK_RAW_A              VN_U32(0x3184)
#define Z63_VN_STOCK_RAW_B              VN_U32(0x3185)
#define Z63_VN_FILE_SINGLE_ID           VN_U32(0x31e1) /* Single extra row (e.g. R3D NE) */
#define Z63_VN_M3_GROUP_GRADES          VN_U32(1)
#define Z63_VN_M3_GROUP_SINGLE          VN_U32(2)

/* --- Projected row counts --- */
#define Z63_VN_FILE_STOCK_COUNT         VN_U32(10)
/* Projected 0x116 order: stock through HQ, three grades, both H.265
 * families with four reduced targets each, H.264, single format. */
#define Z63_VN_M3_GROUP_RATES           VN_U32(3)
#define Z63_VN_RATE_BASE                VN_U32(0x7200)
#define Z63_VN_RATE_STEPS               VN_U32(4)
#define Z63_VN_RATE_COUNT               (2u * Z63_VN_RATE_STEPS)
#define Z63_VN_HV10_INDEX               VN_U32(8)
#define Z63_VN_HV8_INDEX                (Z63_VN_HV10_INDEX + 2u + Z63_VN_RATE_STEPS)
#define Z63_VN_FILE_PROJ_COUNT          (14u + Z63_VN_RATE_COUNT)
#define Z63_VN_TONE_STOCK_COUNT         VN_U32(9)
#define Z63_VN_TONE_PROJ_COUNT          VN_U32(13)
#define Z63_VN_FILE_DONOR_INDEX         VN_U32(3)
#define Z63_VN_TONE_DONOR_INDEX         VN_U32(5)
#define Z63_VN_EVENT_COUNT              VN_U32(16)

/* --- Stock 0x10A root video menu descriptor (holds 0x31B5) --- */
#define Z63_VN_ROOT_PAGE_VA             VN_U64(0xa02908f10)
#define Z63_VN_ROOT_DESC_VA             VN_U64(0xa028cae10)
#define Z63_VN_ROOT_CALLBACKS_VA        VN_U64(0xa028f55e0)
#define Z63_VN_ROOT_DESC_FLAGS          VN_U32(0x80001003)
#define Z63_VN_ROOT_HEADER_VA           VN_U64(0x43cb3758)
#define Z63_VN_ROOT_ROWS_VA             VN_U64(0x43cb3868)
#define Z63_VN_ROOT_EVENTS_VA           VN_U64(0x43cb4028)
#define Z63_VN_ROOT_HEADER_FNV          VN_U32(0xc1382318)
#define Z63_VN_ROOT_ROWS_FNV            VN_U32(0x935c5de8)
#define Z63_VN_ROOT_EVENTS_FNV          VN_U32(0x866ea19c)

/* --- Stock 0x116 (video file type) descriptor & FNV-1a pins --- */
#define Z63_VN_FILE_DESC_VA             VN_U64(0xa028cb1d0)
#define Z63_VN_FILE_CALLBACKS_VA        VN_U64(0xa028f5950)
#define Z63_VN_FILE_EVENTS_ROM_VA       VN_U64(0x43ceb678)
#define Z63_VN_FILE_DESC_BYTES          VN_U32(80)
#define Z63_VN_FILE_CB_BYTES            VN_U32(40)
#define Z63_VN_FILE_HEADER_BYTES        VN_U32(680)
#define Z63_VN_FILE_ROWS_BYTES          VN_U32(440)
#define Z63_VN_FILE_EVENTS_BYTES        VN_U32(80)
#define Z63_VN_FILE_EVENTS_ROM_BYTES    VN_U32(5120)
#define Z63_VN_FILE_DESC_FNV            VN_U32(0xbfed543f)
#define Z63_VN_FILE_CB_FNV              VN_U32(0xd9916e92)
#define Z63_VN_FILE_HEADER_FNV          VN_U32(0x43b39163)
#define Z63_VN_FILE_ROWS_FNV            VN_U32(0xb346fb8d)
#define Z63_VN_FILE_EVENTS_FNV          VN_U32(0xd1ff0e0f)
#define Z63_VN_FILE_EVENTS_ROM_FNV      VN_U32(0x26ca2145)

/* --- Stock 0x117 (tone mode) descriptor & FNV-1a pins --- */
#define Z63_VN_TONE_DESC_VA             VN_U64(0xa028cb220)
#define Z63_VN_TONE_CALLBACKS_VA        VN_U64(0xa028f5978)
#define Z63_VN_TONE_EVENTS_ROM_VA       VN_U64(0x43ceca78)
#define Z63_VN_TONE_DESC_BYTES          VN_U32(80)
#define Z63_VN_TONE_CB_BYTES            VN_U32(40)
#define Z63_VN_TONE_HEADER_BYTES        VN_U32(476)
#define Z63_VN_TONE_ROWS_BYTES          VN_U32(396)
#define Z63_VN_TONE_EVENTS_BYTES        VN_U32(72)
#define Z63_VN_TONE_EVENTS_ROM_BYTES    VN_U32(2560)
#define Z63_VN_TONE_DESC_FNV            VN_U32(0xfc61a60c)
#define Z63_VN_TONE_CB_FNV              VN_U32(0xfe976fa1)
#define Z63_VN_TONE_HEADER_FNV          VN_U32(0x91e1f5a2)
#define Z63_VN_TONE_ROWS_FNV            VN_U32(0x75e9b2af)
#define Z63_VN_TONE_EVENTS_FNV          VN_U32(0x2b6a8a40)
#define Z63_VN_TONE_EVENTS_ROM_FNV      VN_U32(0x11325341)

/* --- Camera setting keys --- */
#define Z63_VN_KEY_FILE_TYPE            VN_U32(0x06000f06)
#define Z63_VN_KEY_TONE_PRORES          VN_U32(0x06000f3d)
#define Z63_VN_KEY_TONE_H265            VN_U32(0x06000f3e)

/* --- Native event codes & widget IDs --- */
#define Z63_VN_EV_RIGHT_0               VN_U32(0x02b3)
#define Z63_VN_EV_RIGHT_1               VN_U32(0x02cc)
#define Z63_VN_EV_OK_0                  VN_U32(0x02b8)
#define Z63_VN_EV_OK_1                  VN_U32(0x02db)
#define Z63_VN_NAV_TOUCH_TAG            VN_U32(0x0335)

#define Z63_VN_WIDGET_FILE_LABEL        VN_U32(0x0637)
#define Z63_VN_WIDGET_FILE_FRAME        VN_U32(0x0631)
#define Z63_VN_WIDGET_FILE_AREA         VN_U32(0x0632)
#define Z63_VN_WIDGET_TONE_LABEL        VN_U32(0x0636)
#define Z63_VN_WIDGET_TONE_FRAME        VN_U32(0x0634)
#define Z63_VN_WIDGET_TONE_AREA         VN_U32(0x0633)

#define Z63_VN_BADGE_TEXT_SLOT          VN_U32(0x46)
#define Z63_VN_BADGE_ROW_TAG            VN_U32(0x4dc0)
#define Z63_VN_BADGE_PR_SLOT            VN_U32(2)
#define Z63_VN_BADGE_HV10_SLOT          VN_U32(3)
#define Z63_VN_SOUND_COMMIT             VN_U32(0x016d)
#define Z63_VN_COMMIT_DELAY             VN_U32(0x1388)

/* --- Stock NOR function addresses --- */
#define Z63_VN_STOCK_VIDEO_GET          VN_U64(0x403ffcd0)
#define Z63_VN_STOCK_VIDEO_SET          VN_U64(0x403ffcd4)
#define Z63_VN_STOCK_VIDEO_PAIR         VN_U64(0x403ffcec)
#define Z63_VN_STOCK_PAGE_STACK         VN_U64(0x403ee108)
#define Z63_VN_STOCK_ROW_STATE          VN_U64(0x403c2f78)
/* C2.01 0x403c3018 writes the byte read by 0x403c2eac, indexed by row ID. */
#define Z63_VN_STOCK_ROW_FLAGS          VN_U64(0xa03415a48)
#define Z63_VN_STOCK_ROW_FIRST          VN_U32(0x298a)
#define Z63_VN_STOCK_CURSOR_MODE        VN_U64(0x403bf168)
#define Z63_VN_STOCK_CURSOR_SET         VN_U64(0x403c0f8c)
#define Z63_VN_STOCK_MARK               VN_U64(0x403c0ffc)

#define Z63_VN_STOCK_WIDGET_FIND        VN_U64(0x403ada94)
#define Z63_VN_STOCK_LABEL_TEXT         VN_U64(0x4040a1ac)
#define Z63_VN_STOCK_LABEL_SHOW         VN_U64(0x40409f74)
#define Z63_VN_STOCK_LABEL_GEOM         VN_U64(0x40409fb4)
#define Z63_VN_STOCK_FRAME_GEOM         VN_U64(0x40409fac)
#define Z63_VN_STOCK_AREA_STYLE         VN_U64(0x40405600)
#define Z63_VN_STOCK_PAGE_REDRAW        VN_U64(0x403edbdc)

#define Z63_VN_STOCK_FILE_ENTRY         VN_U64(0x4058fe68)
#define Z63_VN_STOCK_FILE_PICK          VN_U64(0x40590708)
#define Z63_VN_STOCK_FILE_REFRESH       VN_U64(0x40590218)
#define Z63_VN_STOCK_FILE_MOVE_KEY      VN_U64(0x40590464)
#define Z63_VN_STOCK_FILE_MOVE_TOUCH    VN_U64(0x405904fc)

#define Z63_VN_STOCK_TONE_ENTRY_BASE    VN_U64(0x405907dc)
#define Z63_VN_STOCK_TONE_ENTRY_ACTIVE  VN_U64(0x40590c28)
#define Z63_VN_STOCK_TONE_PICK          VN_U64(0x40590fc0)
#define Z63_VN_STOCK_TONE_MOVE_KEY      VN_U64(0x40590d74)
#define Z63_VN_STOCK_TONE_MOVE_TOUCH    VN_U64(0x40590f50)

#define Z63_VN_STOCK_UI_SOUND           VN_U64(0x40403ad0)
#define Z63_VN_STOCK_UI_SOUND_CTX       VN_U64(0x40403a6c)
#define Z63_VN_STOCK_COMMIT_SOUND       VN_U64(0x403e5e70)
#define Z63_VN_STOCK_COMMIT_WAIT        VN_U64(0x403fba54)
#define Z63_VN_STOCK_COMMIT_SYNC        VN_U64(0x403e6ea8)

#define Z63_VN_STOCK_TEXT_STORE         VN_U64(0x404066c8)
#define Z63_VN_STOCK_ROW_WIDGET         VN_U64(0x4052c900)
#define Z63_VN_STOCK_WIDGET_RESET       VN_U64(0x4040a028)
#define Z63_VN_STOCK_WIDGET_DIRTY       VN_U64(0x404057c4)
#define Z63_VN_STOCK_WIDGET_SET         VN_U64(0x40409f44)

#endif /* FENESTRA_Z63_VIDEO_NATIVE_PAGES_ADDRS_H */
