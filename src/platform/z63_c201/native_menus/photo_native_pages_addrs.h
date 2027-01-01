/* Verified Nikon Z6III C2.01 addresses and descriptor pins for native Photo
 * pages 43 (Image quality), 44 (Image area), and 45 (Tone mode).
 * All raw firmware hex addresses live solely in this header (R-ARCH-11).
 * Verified against original Z6III C2.01 firmware (base 0x40160000). */
#ifndef FENESTRA_Z63_PHOTO_NATIVE_PAGES_ADDRS_H
#define FENESTRA_Z63_PHOTO_NATIVE_PAGES_ADDRS_H

#include <stdint.h>

/* Page IDs and stock identities ((page_id << 16) | group=2). */
#define Z63_PNP_PAGE_IMAGE_ID        43u
#define Z63_PNP_PAGE_AREA_ID         44u
#define Z63_PNP_PAGE_TONE_ID         45u
#define Z63_PNP_PAGE_SDR_ID          0x700Du

#define Z63_PNP_IDENTITY_IMAGE       UINT32_C(0x002b0002)
#define Z63_PNP_IDENTITY_AREA        UINT32_C(0x002c0002)
#define Z63_PNP_IDENTITY_TONE        UINT32_C(0x002d0002)

/* Stock Photo page 43 (Image quality / area entry) pins. */
#define Z63_PNP_IMAGE_DESC_ADDR      UINT64_C(0xa028d8560)
#define Z63_PNP_IMAGE_CALLBACKS_ADDR UINT64_C(0xa028f3808)
#define Z63_PNP_IMAGE_DESC_FLAGS     UINT32_C(0x80001000)
#define Z63_PNP_IMAGE_ROWS_ADDR      UINT64_C(0x43eabdf0)
#define Z63_PNP_IMAGE_EVENTS_ADDR    UINT64_C(0x43eabe48)
#define Z63_PNP_IMAGE_EV1_ADDR       UINT64_C(0x43f0a920)
#define Z63_PNP_IMAGE_STOCK_COUNT    2u
#define Z63_PNP_IMAGE_ROW0_ID        UINT32_C(0x2a27)
#define Z63_PNP_IMAGE_ROW1_TEXT      UINT32_C(1785)
#define Z63_PNP_IMAGE_ROW1_ID        UINT32_C(0x2d89)

/* Stock Photo page 44 (Image area) pins. */
#define Z63_PNP_AREA_DESC_ADDR       UINT64_C(0xa028d85b0)
#define Z63_PNP_AREA_CALLBACKS_ADDR  UINT64_C(0xa028f3830)
#define Z63_PNP_AREA_DESC_FLAGS      UINT32_C(0x80001008)
#define Z63_PNP_AREA_ROWS_ADDR       UINT64_C(0x43eabfac)
#define Z63_PNP_AREA_EVENTS_ADDR     UINT64_C(0x43eac088)
#define Z63_PNP_AREA_HANDLERS_ADDR   UINT64_C(0x43f0ab20)
#define Z63_PNP_AREA_EV4_ADDR        UINT64_C(0x43f0b420)
#define Z63_PNP_AREA_STOCK_COUNT     5u
#define Z63_PNP_AREA_ROW0_ID         UINT32_C(0x2c5b) /* FX */
#define Z63_PNP_AREA_ROW1_ID         UINT32_C(0x2a28) /* DX */
#define Z63_PNP_AREA_ROW2_ID         UINT32_C(0x2c59) /* 4:3 (retired stock slot) */
#define Z63_PNP_AREA_ROW2_TEXT       UINT32_C(1096)
#define Z63_PNP_AREA_ROW2_WORD4      UINT32_C(0x101000)
#define Z63_PNP_AREA_ROW3_ID         UINT32_C(0x2c5a) /* 1:1 */
#define Z63_PNP_AREA_ROW4_ID         UINT32_C(0x2ccf) /* 16:9 */

/* Stock Photo page 45 (Tone mode) pins. */
#define Z63_PNP_TONE_DESC_ADDR       UINT64_C(0xa028d8600)
#define Z63_PNP_TONE_CALLBACKS_ADDR  UINT64_C(0xa028f36f0)
#define Z63_PNP_TONE_DESC_FLAGS      UINT32_C(0x80001008)
#define Z63_PNP_TONE_ROWS_ADDR       UINT64_C(0x43eac28c)
#define Z63_PNP_TONE_EVENTS_ADDR     UINT64_C(0x43eac2e8)
#define Z63_PNP_TONE_EV0_ADDR        UINT64_C(0x43f0b660)
#define Z63_PNP_TONE_EV1_ADDR        UINT64_C(0x43f0b880)
#define Z63_PNP_TONE_ENTER           UINT64_C(0x406257e0)
#define Z63_PNP_TONE_SDR_SET         UINT64_C(0x406259e8)
#define Z63_PNP_TONE_HLG_SET         UINT64_C(0x406259f8)
#define Z63_PNP_RIGHT_NOOP           UINT64_C(0x403c2c5c)
#define Z63_PNP_RIGHT_CONDITION      UINT64_C(0x403c2d14)
#define Z63_PNP_NEXT_STAY            UINT32_C(0x712)
#define Z63_PNP_NEXT_HISTORY         UINT32_C(0x713)
#define Z63_PNP_TONE_EVENT_COUNT     17u
#define Z63_PNP_TONE_STOCK_COUNT     2u
#define Z63_PNP_TONE_ROW0_ID         UINT32_C(0x2e18) /* SDR */
#define Z63_PNP_TONE_ROW1_ID         UINT32_C(0x2e19) /* HLG */

/* Common native UI addresses (verified in EG firmware). */
#define Z63_PNP_PAGE_CLOSE_CB        UINT64_C(0x403c32c8)
#define Z63_PNP_STOCK_UI_ENTER       UINT64_C(0x406087a0)
#define Z63_PNP_STOCK_UI_ENTER_WORD  UINT32_C(0xf81e0ffe)

/* Event IDs. */
#define Z63_PNP_EV_TERMINAL          UINT32_C(0x3f2)
#define Z63_PNP_EV_BACK              UINT32_C(0x2ab)
#define Z63_PNP_EV_SELECT_0          UINT32_C(0x2b3)
#define Z63_PNP_EV_SELECT_1          UINT32_C(0x2b8)
#define Z63_PNP_EV_SELECT_2          UINT32_C(0x2cc)
#define Z63_PNP_EV_SELECT_3          UINT32_C(0x2db)

/* Added Fenestra row IDs on Photo pages (matching 57fe7261). */
#define Z63_PNP_ROW_AREA_239_ID      UINT32_C(0x7f70)
#define Z63_PNP_ROW_AREA_6524_ID     UINT32_C(0x7f71)
#define Z63_PNP_ROW_RAW_ID           UINT32_C(0x7f72)
#define Z63_PNP_ROW_SDR_JPEG_ID      UINT32_C(0x7f73)
#define Z63_PNP_ROW_SDR_HEIF_ID      UINT32_C(0x7f74)
#define Z63_PNP_ROW_SDR_ULTRA_ID     UINT32_C(0x7f75)

#endif
