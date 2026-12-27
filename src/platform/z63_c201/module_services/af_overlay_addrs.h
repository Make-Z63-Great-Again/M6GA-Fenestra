/* Verified Nikon Z6III C2.01 addresses for camera.af.subject_overlay v1.
 * Kept solely in this header so R-ARCH-11 sees zero raw firmware hex
 * addresses in af_overlay.c. */
#ifndef FENESTRA_Z63_AF_OVERLAY_ADDRS_H
#define FENESTRA_Z63_AF_OVERLAY_ADDRS_H

#include <stdint.h>

/* Stock AF menu page 0x92 metadata pins. */
#define Z63_AF_OVL_PAGE_ADDR         UINT64_C(0xa02906210)
#define Z63_AF_OVL_DESC_ADDR         UINT64_C(0xa028da590)
#define Z63_AF_OVL_DESC_FLAGS        UINT32_C(0x80001000)
#define Z63_AF_OVL_HEADER_ADDR       UINT64_C(0x43ec97a8)
#define Z63_AF_OVL_ROWS_ADDR         UINT64_C(0x43ec98b8)
#define Z63_AF_OVL_EVENTS_ADDR       UINT64_C(0x43ec99f0)
#define Z63_AF_OVL_CALLBACKS_ADDR    UINT64_C(0xa028f45a0)
#define Z63_AF_OVL_STOCK_CB2         UINT64_C(0x403c32c8)

/* Stock AF context & DSID getter callees. */
#define Z63_AF_OVL_STOCK_CONTEXT     UINT64_C(0x40509bdc)
#define Z63_AF_OVL_STOCK_SETTING_GET UINT64_C(0x403ffcd0)
#define Z63_AF_OVL_SETTING_WORD      UINT32_C(0x14337cfb)
#define Z63_AF_OVL_FOCUS_KEY         UINT32_C(0x0600056c)
#define Z63_AF_OVL_AREA_KEY          UINT32_C(0x0600056d)
#define Z63_AF_OVL_SUBJECT_KEY       UINT32_C(0x0600058d)

/* C2.01 thermal monitor: four-entry sample rings and stock warning states.
 * No calls to the diagnostic sampler (it also updates the camera UI). */
#define Z63_AF_TEMP_DIGITAL          UINT64_C(0xa02f94db0)
#define Z63_AF_TEMP_ADC              UINT64_C(0xa02f94dd4)
#define Z63_AF_TEMP_ENABLED          UINT64_C(0xa02f94e58)
#define Z63_AF_TEMP_LEVELS           UINT64_C(0xa02f94fb8)
#define Z63_AF_TEMP_PROFILE          UINT64_C(0xa02f94e68)
#define Z63_AF_TEMP_DIGITAL_STEP     UINT64_C(0x40c8d6f0)
#define Z63_AF_TEMP_DIGITAL_WORD     UINT32_C(0x3900554e)
#define Z63_AF_TEMP_ADC_STEP         UINT64_C(0x40c8dcc8)
#define Z63_AF_TEMP_ADC_WORD         UINT32_C(0x3900040c)
#define Z63_AF_TEMP_LEVEL_GET        UINT64_C(0x40c8e774)
#define Z63_AF_TEMP_LEVEL_WORD       UINT32_C(0xd289f708)

/* Stock AF page 0x92 row geometry. */
#define Z63_AF_OVL_STOCK_ROWS        7u
#define Z63_AF_OVL_ALL_ROWS          8u
#define Z63_AF_OVL_ROW0_ID           UINT32_C(0x2d7f)
#define Z63_AF_OVL_ROW1_ID           UINT32_C(0x2d80)
#define Z63_AF_OVL_ROW2_ID           UINT32_C(0x2d81)
#define Z63_AF_OVL_ROW3_ID           UINT32_C(0x2e75)
#define Z63_AF_OVL_ROW4_ID           UINT32_C(0x2d82)
#define Z63_AF_OVL_ROW5_ID           UINT32_C(0x2e76)
#define Z63_AF_OVL_ROW6_ID           UINT32_C(0x2d83)

#endif
