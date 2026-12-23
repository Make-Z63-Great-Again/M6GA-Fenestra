#ifndef FENESTRA_Z63_SDK_MENU_IDS_H
#define FENESTRA_Z63_SDK_MENU_IDS_H

#include "../port.h"
#include "../menu_layout.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"
#include "fenestra_memory.h"
#include "fenestra_native_namespace.h"

enum {
    SETUP_PAGE = 690u,
    VIDEO_PAGE = 0x10Au,
    MONITOR_PAGE = 0x193u,
    FENESTRA_PAGE = 0x7000u,
    ABOUT_PAGE = FX_NATIVE_ABOUT_PAGE,
    H265_OPTION_PAGE = 0x7004u,
    NRAW_OPTION_PAGE = 0x7005u,
    DESQ_OPTION_PAGE = 0x7006u,
    PHOTO_CATEGORY_PAGE = 0x7014u,
    VIDEO_CATEGORY_PAGE = 0x7015u,
    FOCUS_CATEGORY_PAGE = 0x7016u,
    SYSTEM_CATEGORY_PAGE = 0x7017u,
    WAV_OPTION_PAGE = 0x7008u,
    FX_Z63_AF_OVERLAY_PAGE = 0x7011u,
    FX_Z63_AF_OVERLAY_ROW_ID = 0x7f88u,
    FX_Z63_AF_OVERLAY_TEXT_BASE = 3424u,
    FX_Z63_AF_OVERLAY_TEXT_COUNT = 5u,
    NLONR_OPTION_PAGE = 0x7009u,
    LOG_OPTION_PAGE = 0x700Au,
    VA_OPTION_PAGE = 0x700Bu,
    BL_OPTION_PAGE = 0x700Cu,
    PRORES_OPTION_PAGE = 0x7007u,
    LUT_OPTION_PAGE = 0x7019u,
    LUT_SETTINGS_PAGE = 0x701Bu,
    STOCK_ROWS = 50u,
    MONITOR_STOCK_ROWS = FX_Z63_MONITOR_STOCK_ROWS,
    MONITOR_BL_ROW = 29u,
    MONITOR_BL_ROW_ID = 0x3487u,
    BL_EVENT_COUNT = 23u,
    MONITOR_VIEW_ASSIST_ROW = FX_Z63_MONITOR_VIEW_ASSIST_ROW,
    DONOR_ROW = 47u,
    NRAW_DONOR_ROW = 9u,
    FENESTRA_TEXT = 3285u,
    MASTER_SWITCH_TEXT,
    MASTER_STATUS_TEXT,
    RESTORE_FACTORY_TEXT,
    BACK_TEXT,
    H265_ROW_TEXT,
    NRAW_ROW_TEXT,
    DESQ_ROW_TEXT,
    PRORES_ROW_TEXT,
    H265_TITLE_TEXT,
    NRAW_TITLE_TEXT,
    DESQ_TITLE_TEXT,
    PRORES_TITLE_TEXT,
    H265_OPT_TEXT,
    PRORES_OPT_TEXT = H265_OPT_TEXT + 5u,
    NRAW_OPT_TEXT = PRORES_OPT_TEXT + 4u,
    DESQ_OPT_TEXT = NRAW_OPT_TEXT + 4u,
    OG_OPT_TEXT = FX_Z63_ITEM51_OG_TEXT_BASE,
    WAV_TITLE_TEXT = 3327u,
    WAV_ROW_TEXT,
    WAV_OPT_TEXT,
    BL_ROW_TEXT = 3334u,
    BL_TITLE_TEXT,
    BL_OFF_TEXT,
    BL_ON_TEXT,
    LOG_ROW_TEXT = 3338u,
    LOG_TITLE_TEXT,
    NLONR_TITLE_TEXT,
    VA_TITLE_TEXT,
    LOG_OPT_TEXT,
    NLONR_OPT_TEXT = LOG_OPT_TEXT + FX_Z63_LOG_COUNT,
    VA_OPT_TEXT = NLONR_OPT_TEXT + FX_Z63_NLOG_NR_COUNT,
    SDR_MODE_TEXT = 3351u,
    SDR_TITLE_TEXT,
    SDR_OPT_TEXT,
    AREA_43_TEXT = SDR_OPT_TEXT + 2u,
    AREA_239_TEXT,
    AREA_XPAN_TEXT,
    RAW_UNCROP_ROW_TEXT,
    EXT_TEXT_BASE = 3368u,
    EXT_TEXT_END = EXT_TEXT_BASE + 56u,
    CAT_PHOTO_TEXT = EXT_TEXT_END + 5u,
    CAT_VIDEO_TEXT,
    CAT_FOCUS_TEXT,
    CAT_SYSTEM_TEXT,
    CAT_PHOTO_TITLE_TEXT,
    CAT_VIDEO_TITLE_TEXT,
    CAT_FOCUS_TITLE_TEXT,
    CAT_SYSTEM_TITLE_TEXT,
    CAT_ROW_TEXT_BASE,
    CAT_ROW_TEXT_SLOTS = 32u,
    CAT_ROW_TEXT_END = CAT_ROW_TEXT_BASE + CAT_ROW_TEXT_SLOTS,
    VIDEO_HELP = CAT_ROW_TEXT_END,
    VIDEO_HELP_END = VIDEO_HELP + 5u,
    THERMAL_SWITCH_TEXT = 3480u,
    DEV_MODE_TEXT = 3481u,
    LUT_ROW_TEXT = 3482u,
    LUT_TITLE_TEXT,
    LUT_OFF_TEXT,
    LUT_OPT_TEXT,
    LUT_SETTINGS_TEXT = LUT_OPT_TEXT + FX_Z63_LUT3D_SLOTS,
    LUT_SETTINGS_TITLE_TEXT,
    LUT_STRENGTH_OPT_TEXT,
    LUT_KIND_OPT_TEXT = LUT_STRENGTH_OPT_TEXT + 4u,
    LUT_MODE_OPT_TEXT = LUT_KIND_OPT_TEXT + FX_Z63_LUT3D_KIND_COUNT,
    LUT_PHOTO_LOG_TEXT = LUT_MODE_OPT_TEXT + FX_Z63_VA_MODE_COUNT,
    LUT_TEXT_END = LUT_PHOTO_LOG_TEXT + 2u,
    CAT_ROW_TEXT_EXTRA = LUT_TEXT_END,
    ONE_CLICK_TEXT = 3478u,
    THANKS_TEXT = 3479u,
    TEXT_BANK_END = 3670u,
};
_Static_assert(LUT_ROW_TEXT == 3482u && LUT_TEXT_END <= TEXT_BANK_END,
               "LUT texts must use the reserved tail of the menu bank");
_Static_assert(THERMAL_SWITCH_TEXT == 3480u && THERMAL_SWITCH_TEXT < LUT_ROW_TEXT,
               "thermal text must follow the reserved C4 WAV text block");
_Static_assert(OG_OPT_TEXT == DESQ_OPT_TEXT + 8u, "Open Gate text IDs follow Desqueeze");
_Static_assert(OG_OPT_TEXT + FX_Z63_ITEM51_OG_TEXT_COUNT == WAV_TITLE_TEXT,
               "Open Gate text IDs fit before WAV title");
_Static_assert(RAW_UNCROP_ROW_TEXT + 1u <= EXT_TEXT_BASE,
               "photo text IDs fit before extension text IDs");
_Static_assert(EXT_TEXT_END == FX_Z63_AF_OVERLAY_TEXT_BASE,
               "AF overlay text IDs follow the extension rows");
_Static_assert(FX_Z63_AF_OVERLAY_TEXT_BASE + FX_Z63_AF_OVERLAY_TEXT_COUNT == CAT_PHOTO_TEXT,
               "category text IDs follow AF overlay text IDs");
#define FEATURE_HELP_TEXT_BASE (CAT_ROW_TEXT_EXTRA + 1u)
#define FEATURE_HELP_TEXT_COUNT (Z63_FEATURE_DEHAZE + 1u)
#define FEATURE_HELP_TEXT_END (FEATURE_HELP_TEXT_BASE + FEATURE_HELP_TEXT_COUNT)
#define MAIN_HELP_TEXT_BASE FEATURE_HELP_TEXT_END
#define MAIN_HELP_TEXT_END (MAIN_HELP_TEXT_BASE + 10u)
#define LUT_PREV_TEXT MAIN_HELP_TEXT_END
#define LUT_NEXT_TEXT (MAIN_HELP_TEXT_END + 1u)
_Static_assert(LUT_NEXT_TEXT + 1u <= TEXT_BANK_END,
               "Fenestra help and LUT paging text IDs fit before text bank end");

/* About page: entry label, entry help, then one (label, help) pair per row. */
enum {
    ABOUT_ROWS = 5u,
    ABOUT_TEXT = 3640u,
    ABOUT_HELP_TEXT,
    ABOUT_ROW_TEXT,
    ABOUT_TEXT_END = ABOUT_ROW_TEXT + ABOUT_ROWS * 2u,
    ABOUT_ENTRY_ROW_ID = 0x7ffcu,
    ABOUT_ROW_ID = 0x7fe0u
};
_Static_assert(ABOUT_TEXT > LUT_NEXT_TEXT && ABOUT_TEXT_END <= 3669u,
               "About text IDs use the free tail of the menu text bank");

#include "../video_native_menu.h"

enum { HOT_LOAD_TEXT = 3668u, R3D_FILE_TEXT = 3669u };
_Static_assert((uint32_t)HOT_LOAD_TEXT > (uint32_t)LUT_NEXT_TEXT &&
               (uint32_t)R3D_FILE_TEXT < (uint32_t)TEXT_BANK_END,
               "R3D file text ID must use the free tail of the menu text bank");

#define CATEGORY_BUF_CHARS 48u

#endif
