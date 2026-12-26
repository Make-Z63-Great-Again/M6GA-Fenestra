/* Verified Nikon Z6III C2.01 addresses for z63.opengate v2.
 * Shared by opengate_svc.c, opengate_af.c and PIE-safe opengate_gates.S
 * so R-ARCH-11 sees zero raw firmware hex addresses inside .c files.
 *
 * Route site summary (108 unique sites, ZERO imenu.* sites):
 *   frame.*            : 17 (cursor, mark, select, 8 N-RAW rows, 6 H.265 rows)
 *   geom.plan.*        :  2 (bl, tail)
 *   nraw.header.*      :  2 (0..1)
 *   geom.replan        :  1
 *   geom.sens_copy     :  1
 *   geom.dims.*        :  5 (0..4)
 *   geom.tail.*        :  3 (d78c, d804, da18 -> opengate_gates.S)
 *   geom.eb40.*        :  5 (0..4)
 *   geom.ebc0.*        :  2 (0..1)
 *   geom.ec38.*        :  3 (0..2)
 *   geom.ee00.* / t.*  : 12 (9 BL + 3 B tail)
 *   geom.cls.*         : 17 (0..16)
 *   prores.container.* :  6 (3 apch + 3 aprh; note cont2 0x40d1b770 overlaps
 *                            rewrite/prores_grades RWPR_DESCRIBE_CALL)
 *   af.*               : 30 (7 family, 1 area, 13 grid, 5 zoom, 2 bounds,
 *                            1 display, 1 lit)
 *   prores.row.*       :  2
 *   TOTAL              : 108
 */
#ifndef FENESTRA_Z63_OPENGATE_ADDRS_H
#define FENESTRA_Z63_OPENGATE_ADDRS_H

#ifdef __ASSEMBLER__
#define OG_U64(x) x
#define OG_U32(x) x
#else
#include <stdint.h>
#define OG_U64(x) UINT64_C(x)
#define OG_U32(x) UINT32_C(x)
#endif

/* --- Host fixture redirection span for stock RAM words --- */
#define Z63_OG_HOST_SPAN_BEGIN       OG_U64(0xa02980000)
#define Z63_OG_HOST_SPAN_END         OG_U64(0xa04b00000)

/* --- N-RAW header buffer DRAM range (aarch64 freestanding guard) --- */
#define Z63_OG_A3_MIN                OG_U64(0xa00000000)
#define Z63_OG_A3_MAX                OG_U64(0xa40000000)

/* --- Frame size native menu page (0x118) --- */
#define Z63_OG_FRAME_PAGE_ADDRESS    OG_U64(0xa02909450)
#define Z63_OG_FRAME_DESCRIPTOR      OG_U64(0xa028cb270)
#define Z63_OG_FRAME_HEADER          OG_U64(0x43cb6138)
#define Z63_OG_FRAME_ROWS_ADDRESS    OG_U64(0x43cb628c)
#define Z63_OG_FRAME_EVENTS_ADDRESS  OG_U64(0x43cb7860)
#define Z63_OG_FRAME_CALLBACKS       OG_U64(0xa028f5900)
#define Z63_OG_FRAME_PAGE_ID         OG_U32(0x118)
#define Z63_OG_FRAME_PAGE_IDENTITY   OG_U32(0x01180002)
#define Z63_OG_FRAME_DESC_FLAGS      OG_U32(0x80001008)

/* --- Geometry records, blocks and stock state words --- */
#define Z63_OG_REC6                  OG_U64(0xa0298eca0)
#define Z63_OG_REC4                  OG_U64(0xa0298eebc)
#define Z63_OG_BLOCK_STOCK           OG_U64(0xa02bc8090)
#define Z63_OG_BLOCK_OPEN            OG_U64(0xa02bc8070)
#define Z63_OG_SLOT_FILE_TYPE        OG_U64(0xa03f0eee0)
#define Z63_OG_SLOT_KEY_0F4E         OG_U64(0xa03f0f110)
#define Z63_OG_SLOT_KEY_0F50         OG_U64(0xa03f0f118)
#define Z63_OG_PRORES_SIZE           OG_U64(0xa03324d74)
#define Z63_OG_PRORES_RATE           OG_U64(0xa03324d70)
#define Z63_OG_MOVIE_WORD            OG_U64(0xa048bb160)
#define Z63_OG_MOVIE_STATE           OG_U64(0xa03d857e0)
#define Z63_OG_PIPE_STATE            OG_U64(0xa03d42100)
#define Z63_OG_PIPE_CLASS            OG_U64(0xa03d42108)
#define Z63_OG_MOVIE_WORK            OG_U64(0xa03324ce0)
#define Z63_OG_MOVIE_OUT             OG_U64(0xa03324dc8)
#define Z63_OG_SENS_COPY1            OG_U64(0xa04afca40)
#define Z63_OG_SENS_COPY2            OG_U64(0xa04afca5c)

/* --- Ten geometry table words exchanged by fx_z63_opengate_sync --- */
#define Z63_OG_SYNC_0_ADDR           OG_U64(0xa02bc7944) /* RAW stream source rows, area 3 */
#define Z63_OG_SYNC_1_ADDR           OG_U64(0xa02bc7970) /* readout rows, area 3 */
#define Z63_OG_SYNC_2_ADDR           OG_U64(0xa0298eebe) /* 4K reduction record input rows */
#define Z63_OG_SYNC_3_ADDR           OG_U64(0xa0298f05a) /* 4K vertical block input rows */
#define Z63_OG_SYNC_4_ADDR           OG_U64(0xa0298f0b0) /* 4K vertical block output rows */
#define Z63_OG_SYNC_5_ADDR           OG_U64(0xa02bc820e) /* size function rectangle rows */
#define Z63_OG_SYNC_6_ADDR           OG_U64(0xa02bc80f2) /* 6K active rows */
#define Z63_OG_SYNC_7_ADDR           OG_U64(0xa02bc80fa) /* 6K active top */
#define Z63_OG_SYNC_8_ADDR           OG_U64(0xa02bc8112) /* 4K active rows */
#define Z63_OG_SYNC_9_ADDR           OG_U64(0xa02bc811a) /* 4K active top */

/* --- AF grid kind table --- */
#define Z63_OG_AF_GRID_KINDS         OG_U64(0xa02b91e08)

/* --- Stock NOR function targets --- */
#define Z63_OG_STOCK_ROW_STATE       OG_U64(0x403c2f78)
#define Z63_OG_STOCK_CURSOR          OG_U64(0x403c0f8c)
#define Z63_OG_STOCK_MARK            OG_U64(0x403c0ffc)
#define Z63_OG_STOCK_LOOKUP          OG_U64(0x403fefe0)
#define Z63_OG_STOCK_PLAN            OG_U64(0x4105d07c)
#define Z63_OG_STOCK_NRAW_HEADER     OG_U64(0x4109e61c)
#define Z63_OG_STOCK_PRORES_CONT     OG_U64(0x40cefc9c)
#define Z63_OG_STOCK_PRORES_RAW_CONT OG_U64(0x40cefeb8)
#define Z63_OG_PRORES_ROW_EPILOG     OG_U64(0x40d223f4)
#define Z63_OG_PRORES_RAW_ROW_EPILOG OG_U64(0x40d224b4)
#define Z63_OG_STOCK_APPLIER         OG_U64(0x40f6f014)
#define Z63_OG_STOCK_DIMS            OG_U64(0x4105b32c)
#define Z63_OG_STOCK_MEMCPY          OG_U64(0x4163b5c0)
#define Z63_OG_STOCK_LEAF_EB40       OG_U64(0x4105eb40)
#define Z63_OG_STOCK_LEAF_EBC0       OG_U64(0x4105ebc0)
#define Z63_OG_STOCK_LEAF_EC38       OG_U64(0x4105ec38)
#define Z63_OG_STOCK_LEAF_EE00       OG_U64(0x4105ee00)
#define Z63_OG_STOCK_CLASSIFY        OG_U64(0x41175e5c)
#define Z63_OG_STOCK_SZ_DD44         OG_U64(0x4105dd44)
#define Z63_OG_STOCK_SZ_E078         OG_U64(0x4105e078)
#define Z63_OG_STOCK_SZ_E184         OG_U64(0x4105e184)

#define Z63_AF_STOCK_FAMILY          OG_U64(0x4105d31c)
#define Z63_AF_STOCK_PROP            OG_U64(0x40f0c0b0)
#define Z63_AF_STOCK_GRID            OG_U64(0x40f286ac)
#define Z63_AF_STOCK_ZOOM_GET        OG_U64(0x403ffcd0)
#define Z63_AF_STOCK_BOUNDS          OG_U64(0x403973a4)
#define Z63_AF_STOCK_DISP            OG_U64(0x4105aa10)
#define Z63_AF_STOCK_LIT             OG_U64(0x40f1605c)

/* === Route sites (108 total) === */
#define Z63_OG_PRORES_ROW_SITE        OG_U64(0x40d223f0)
#define Z63_OG_PRORES_ROW_STOCK       OG_U32(0xf9000a68)
#define Z63_OG_PRORES_RAW_ROW_SITE    OG_U64(0x40d224b0)
#define Z63_OG_PRORES_RAW_ROW_STOCK   OG_U32(0xf9000a68)

/* --- Group 1: frame.* (17 sites, all BL) --- */
#define Z63_OG_FRAME_CURSOR_SITE         OG_U64(0x4058f824)
#define Z63_OG_FRAME_CURSOR_STOCK        OG_U32(0x97f8c5da)
#define Z63_OG_FRAME_MARK_SITE           OG_U64(0x4058f834)
#define Z63_OG_FRAME_MARK_STOCK          OG_U32(0x97f8c5f2)
#define Z63_OG_FRAME_SELECT_SITE         OG_U64(0x405938f0)
#define Z63_OG_FRAME_SELECT_STOCK        OG_U32(0x97f9adbc)
#define Z63_OG_FRAME_ROW_50K6_SITE       OG_U64(0x4058f914)
#define Z63_OG_FRAME_ROW_50K6_STOCK      OG_U32(0x97f8cd99)
#define Z63_OG_FRAME_ROW_30K6_SITE       OG_U64(0x4058f930)
#define Z63_OG_FRAME_ROW_30K6_STOCK      OG_U32(0x97f8cd92)
#define Z63_OG_FRAME_ROW_25K6_SITE       OG_U64(0x4058f94c)
#define Z63_OG_FRAME_ROW_25K6_STOCK      OG_U32(0x97f8cd8b)
#define Z63_OG_FRAME_ROW_24K6_SITE       OG_U64(0x4058f968)
#define Z63_OG_FRAME_ROW_24K6_STOCK      OG_U32(0x97f8cd84)
#define Z63_OG_FRAME_ROW_504K_SITE       OG_U64(0x4058f9d8)
#define Z63_OG_FRAME_ROW_504K_STOCK      OG_U32(0x97f8cd68)
#define Z63_OG_FRAME_ROW_304K_SITE       OG_U64(0x4058f9f4)
#define Z63_OG_FRAME_ROW_304K_STOCK      OG_U32(0x97f8cd61)
#define Z63_OG_FRAME_ROW_254K_SITE       OG_U64(0x4058fa10)
#define Z63_OG_FRAME_ROW_254K_STOCK      OG_U32(0x97f8cd5a)
#define Z63_OG_FRAME_ROW_244K_SITE       OG_U64(0x4058fa2c)
#define Z63_OG_FRAME_ROW_244K_STOCK      OG_U32(0x97f8cd53)
#define Z63_OG_FRAME_ROW_H8_30_SITE      OG_U64(0x4058f850)
#define Z63_OG_FRAME_ROW_H8_30_STOCK     OG_U32(0x97f8cdca)
#define Z63_OG_FRAME_ROW_H8_25_SITE      OG_U64(0x4058f86c)
#define Z63_OG_FRAME_ROW_H8_25_STOCK     OG_U32(0x97f8cdc3)
#define Z63_OG_FRAME_ROW_H8_24_SITE      OG_U64(0x4058f888)
#define Z63_OG_FRAME_ROW_H8_24_STOCK     OG_U32(0x97f8cdbc)
#define Z63_OG_FRAME_ROW_H10_30_SITE     OG_U64(0x4058f8a4)
#define Z63_OG_FRAME_ROW_H10_30_STOCK    OG_U32(0x97f8cdb5)
#define Z63_OG_FRAME_ROW_H10_25_SITE     OG_U64(0x4058f8c0)
#define Z63_OG_FRAME_ROW_H10_25_STOCK    OG_U32(0x97f8cdae)
#define Z63_OG_FRAME_ROW_H10_24_SITE     OG_U64(0x4058f8dc)
#define Z63_OG_FRAME_ROW_H10_24_STOCK    OG_U32(0x97f8cda7)

/* --- Group 2: geom.plan.* (2 sites: 1 BL + 1 B tail) --- */
#define Z63_OG_GEOM_PLAN_BL_SITE         OG_U64(0x4105b368)
#define Z63_OG_GEOM_PLAN_BL_STOCK        OG_U32(0x94000745)
#define Z63_OG_GEOM_PLAN_TAIL_SITE       OG_U64(0x4105ae3c)
#define Z63_OG_GEOM_PLAN_TAIL_STOCK      OG_U32(0x14000890)

/* --- Group 3: nraw.header.* (2 sites, all BL) --- */
#define Z63_OG_NRAW_HEADER_0_SITE        OG_U64(0x40e7a10c)
#define Z63_OG_NRAW_HEADER_0_STOCK       OG_U32(0x94089144)
#define Z63_OG_NRAW_HEADER_1_SITE        OG_U64(0x40e7a174)
#define Z63_OG_NRAW_HEADER_1_STOCK       OG_U32(0x9408912a)

/* --- Group 4: geom.replan (1 site, BL) --- */
#define Z63_OG_GEOM_REPLAN_SITE          OG_U64(0x40f681fc)
#define Z63_OG_GEOM_REPLAN_STOCK         OG_U32(0x94001b86)

/* --- Group 5: geom.sens_copy (1 site, BL) --- */
#define Z63_OG_GEOM_SENS_COPY_SITE       OG_U64(0x410ad7ac)
#define Z63_OG_GEOM_SENS_COPY_STOCK      OG_U32(0x94163785)

/* --- Group 6: geom.dims.* (5 sites, all BL) --- */
#define Z63_OG_GEOM_DIMS_0_SITE          OG_U64(0x4105b2c4)
#define Z63_OG_GEOM_DIMS_0_STOCK         OG_U32(0x9400001a)
#define Z63_OG_GEOM_DIMS_1_SITE          OG_U64(0x4105b3c4)
#define Z63_OG_GEOM_DIMS_1_STOCK         OG_U32(0x97ffffda)
#define Z63_OG_GEOM_DIMS_2_SITE          OG_U64(0x4105b44c)
#define Z63_OG_GEOM_DIMS_2_STOCK         OG_U32(0x97ffffb8)
#define Z63_OG_GEOM_DIMS_3_SITE          OG_U64(0x4105b4d4)
#define Z63_OG_GEOM_DIMS_3_STOCK         OG_U32(0x97ffff96)
#define Z63_OG_GEOM_DIMS_4_SITE          OG_U64(0x4105b55c)
#define Z63_OG_GEOM_DIMS_4_STOCK         OG_U32(0x97ffff74)

/* --- Group 7: geom.tail.* (3 sites, all B tail -> opengate_gates.S) --- */
#define Z63_OG_GEOM_TAIL_D78C_SITE       OG_U64(0x4105d78c)
#define Z63_OG_GEOM_TAIL_D78C_STOCK      OG_U32(0x1400016e)
#define Z63_OG_GEOM_TAIL_D804_SITE       OG_U64(0x4105d804)
#define Z63_OG_GEOM_TAIL_D804_STOCK      OG_U32(0x1400021d)
#define Z63_OG_GEOM_TAIL_DA18_SITE       OG_U64(0x4105da18)
#define Z63_OG_GEOM_TAIL_DA18_STOCK      OG_U32(0x140001db)

/* --- Group 8: geom.eb40.* (5 sites, all BL) --- */
#define Z63_OG_GEOM_EB40_0_SITE          OG_U64(0x41054608)
#define Z63_OG_GEOM_EB40_0_STOCK         OG_U32(0x9400294e)
#define Z63_OG_GEOM_EB40_1_SITE          OG_U64(0x41054854)
#define Z63_OG_GEOM_EB40_1_STOCK         OG_U32(0x940028bb)
#define Z63_OG_GEOM_EB40_2_SITE          OG_U64(0x41055290)
#define Z63_OG_GEOM_EB40_2_STOCK         OG_U32(0x9400262c)
#define Z63_OG_GEOM_EB40_3_SITE          OG_U64(0x41055520)
#define Z63_OG_GEOM_EB40_3_STOCK         OG_U32(0x94002588)
#define Z63_OG_GEOM_EB40_4_SITE          OG_U64(0x410566f4)
#define Z63_OG_GEOM_EB40_4_STOCK         OG_U32(0x94002113)

/* --- Group 9: geom.ebc0.* (2 sites, all BL) --- */
#define Z63_OG_GEOM_EBC0_0_SITE          OG_U64(0x41055304)
#define Z63_OG_GEOM_EBC0_0_STOCK         OG_U32(0x9400262f)
#define Z63_OG_GEOM_EBC0_1_SITE          OG_U64(0x41055530)
#define Z63_OG_GEOM_EBC0_1_STOCK         OG_U32(0x940025a4)

/* --- Group 10: geom.ec38.* (3 sites, all BL) --- */
#define Z63_OG_GEOM_EC38_0_SITE          OG_U64(0x41054ab4)
#define Z63_OG_GEOM_EC38_0_STOCK         OG_U32(0x94002861)
#define Z63_OG_GEOM_EC38_1_SITE          OG_U64(0x41054adc)
#define Z63_OG_GEOM_EC38_1_STOCK         OG_U32(0x94002857)
#define Z63_OG_GEOM_EC38_2_SITE          OG_U64(0x4105f00c)
#define Z63_OG_GEOM_EC38_2_STOCK         OG_U32(0x97ffff0b)

/* --- Group 11: geom.ee00.* / geom.ee00t.* (12 sites: 9 BL + 3 B tail) --- */
#define Z63_OG_GEOM_EE00_0_SITE          OG_U64(0x410557e4)
#define Z63_OG_GEOM_EE00_0_STOCK         OG_U32(0x94002587)
#define Z63_OG_GEOM_EE00_1_SITE          OG_U64(0x41056f84)
#define Z63_OG_GEOM_EE00_1_STOCK         OG_U32(0x94001f9f)
#define Z63_OG_GEOM_EE00_2_SITE          OG_U64(0x41057234)
#define Z63_OG_GEOM_EE00_2_STOCK         OG_U32(0x94001ef3)
#define Z63_OG_GEOM_EE00_3_SITE          OG_U64(0x41057324)
#define Z63_OG_GEOM_EE00_3_STOCK         OG_U32(0x94001eb7)
#define Z63_OG_GEOM_EE00_4_SITE          OG_U64(0x410574a0)
#define Z63_OG_GEOM_EE00_4_STOCK         OG_U32(0x94001e58)
#define Z63_OG_GEOM_EE00_5_SITE          OG_U64(0x4105761c)
#define Z63_OG_GEOM_EE00_5_STOCK         OG_U32(0x94001df9)
#define Z63_OG_GEOM_EE00_6_SITE          OG_U64(0x410577b4)
#define Z63_OG_GEOM_EE00_6_STOCK         OG_U32(0x94001d93)
#define Z63_OG_GEOM_EE00_7_SITE          OG_U64(0x4105794c)
#define Z63_OG_GEOM_EE00_7_STOCK         OG_U32(0x94001d2d)
#define Z63_OG_GEOM_EE00_8_SITE          OG_U64(0x4105a4ac)
#define Z63_OG_GEOM_EE00_8_STOCK         OG_U32(0x94001255)
#define Z63_OG_GEOM_EE00T_0_SITE         OG_U64(0x4105f288)
#define Z63_OG_GEOM_EE00T_0_STOCK        OG_U32(0x17fffede)
#define Z63_OG_GEOM_EE00T_1_SITE         OG_U64(0x4105f344)
#define Z63_OG_GEOM_EE00T_1_STOCK        OG_U32(0x17fffeaf)
#define Z63_OG_GEOM_EE00T_2_SITE         OG_U64(0x4105f3b8)
#define Z63_OG_GEOM_EE00T_2_STOCK        OG_U32(0x17fffe92)

/* --- Group 12: geom.cls.* (17 sites, all BL) --- */
#define Z63_OG_GEOM_CLS_0_SITE           OG_U64(0x41160364)
#define Z63_OG_GEOM_CLS_0_STOCK          OG_U32(0x940056be)
#define Z63_OG_GEOM_CLS_1_SITE           OG_U64(0x41160738)
#define Z63_OG_GEOM_CLS_1_STOCK          OG_U32(0x940055c9)
#define Z63_OG_GEOM_CLS_2_SITE           OG_U64(0x411670f0)
#define Z63_OG_GEOM_CLS_2_STOCK          OG_U32(0x94003b5b)
#define Z63_OG_GEOM_CLS_3_SITE           OG_U64(0x4116bca4)
#define Z63_OG_GEOM_CLS_3_STOCK          OG_U32(0x9400286e)
#define Z63_OG_GEOM_CLS_4_SITE           OG_U64(0x4116bd90)
#define Z63_OG_GEOM_CLS_4_STOCK          OG_U32(0x94002833)
#define Z63_OG_GEOM_CLS_5_SITE           OG_U64(0x4116bea0)
#define Z63_OG_GEOM_CLS_5_STOCK          OG_U32(0x940027ef)
#define Z63_OG_GEOM_CLS_6_SITE           OG_U64(0x4116c31c)
#define Z63_OG_GEOM_CLS_6_STOCK          OG_U32(0x940026d0)
#define Z63_OG_GEOM_CLS_7_SITE           OG_U64(0x41175d68)
#define Z63_OG_GEOM_CLS_7_STOCK          OG_U32(0x9400003d)
#define Z63_OG_GEOM_CLS_8_SITE           OG_U64(0x411760d8)
#define Z63_OG_GEOM_CLS_8_STOCK          OG_U32(0x97ffff61)
#define Z63_OG_GEOM_CLS_9_SITE           OG_U64(0x41176344)
#define Z63_OG_GEOM_CLS_9_STOCK          OG_U32(0x97fffec6)
#define Z63_OG_GEOM_CLS_10_SITE          OG_U64(0x41178418)
#define Z63_OG_GEOM_CLS_10_STOCK         OG_U32(0x97fff691)
#define Z63_OG_GEOM_CLS_11_SITE          OG_U64(0x4117896c)
#define Z63_OG_GEOM_CLS_11_STOCK         OG_U32(0x97fff53c)
#define Z63_OG_GEOM_CLS_12_SITE          OG_U64(0x41178b48)
#define Z63_OG_GEOM_CLS_12_STOCK         OG_U32(0x97fff4c5)
#define Z63_OG_GEOM_CLS_13_SITE          OG_U64(0x41178d24)
#define Z63_OG_GEOM_CLS_13_STOCK         OG_U32(0x97fff44e)
#define Z63_OG_GEOM_CLS_14_SITE          OG_U64(0x41179140)
#define Z63_OG_GEOM_CLS_14_STOCK         OG_U32(0x97fff347)
#define Z63_OG_GEOM_CLS_15_SITE          OG_U64(0x41179368)
#define Z63_OG_GEOM_CLS_15_STOCK         OG_U32(0x97fff2bd)
#define Z63_OG_GEOM_CLS_16_SITE          OG_U64(0x41179718)
#define Z63_OG_GEOM_CLS_16_STOCK         OG_U32(0x97fff1d1)

/* --- Group 13: prores.container.* (6 sites, all BL) --- */
#define Z63_OG_PRORES_CONT_0_SITE        OG_U64(0x403526fc)
#define Z63_OG_PRORES_CONT_0_STOCK       OG_U32(0x94267568)
#define Z63_OG_PRORES_RAW_CONT_0_SITE    OG_U64(0x40352708)
#define Z63_OG_PRORES_RAW_CONT_0_STOCK   OG_U32(0x942675ec)
#define Z63_OG_PRORES_CONT_1_SITE        OG_U64(0x40d1b770) /* shared with rewrite/prores_grades RWPR_DESCRIBE_CALL */
#define Z63_OG_PRORES_CONT_1_STOCK       OG_U32(0x97ff514b)
#define Z63_OG_PRORES_RAW_CONT_1_SITE    OG_U64(0x40d1b82c)
#define Z63_OG_PRORES_RAW_CONT_1_STOCK   OG_U32(0x97ff51a3)
#define Z63_OG_PRORES_CONT_2_SITE        OG_U64(0x40d1f064)
#define Z63_OG_PRORES_CONT_2_STOCK       OG_U32(0x97ff430e)
#define Z63_OG_PRORES_RAW_CONT_2_SITE    OG_U64(0x40d1f07c)
#define Z63_OG_PRORES_RAW_CONT_2_STOCK   OG_U32(0x97ff438f)

/* --- Group 14: af.* (30 sites, all BL) --- */
#define Z63_OG_AF_FAMILY_0_SITE          OG_U64(0x4104f610)
#define Z63_OG_AF_FAMILY_0_STOCK         OG_U32(0x94003743)
#define Z63_OG_AF_FAMILY_1_SITE          OG_U64(0x41050544)
#define Z63_OG_AF_FAMILY_1_STOCK         OG_U32(0x94003376)
#define Z63_OG_AF_FAMILY_2_SITE          OG_U64(0x410506dc)
#define Z63_OG_AF_FAMILY_2_STOCK         OG_U32(0x94003310)
#define Z63_OG_AF_FAMILY_3_SITE          OG_U64(0x410508b8)
#define Z63_OG_AF_FAMILY_3_STOCK         OG_U32(0x94003299)
#define Z63_OG_AF_FAMILY_4_SITE          OG_U64(0x41050c70)
#define Z63_OG_AF_FAMILY_4_STOCK         OG_U32(0x940031ab)
#define Z63_OG_AF_FAMILY_5_SITE          OG_U64(0x41050cc4)
#define Z63_OG_AF_FAMILY_5_STOCK         OG_U32(0x94003196)
#define Z63_OG_AF_FAMILY_6_SITE          OG_U64(0x41050dbc)
#define Z63_OG_AF_FAMILY_6_STOCK         OG_U32(0x94003158)
#define Z63_OG_AF_AREA_GET_SITE          OG_U64(0x40f18d14)
#define Z63_OG_AF_AREA_GET_STOCK         OG_U32(0x97ffcce7)
#define Z63_OG_AF_GRID_0_SITE            OG_U64(0x40f0ffe0)
#define Z63_OG_AF_GRID_0_STOCK           OG_U32(0x940061b3)
#define Z63_OG_AF_GRID_1_SITE            OG_U64(0x40f19690)
#define Z63_OG_AF_GRID_1_STOCK           OG_U32(0x94003c07)
#define Z63_OG_AF_GRID_2_SITE            OG_U64(0x40f1a324)
#define Z63_OG_AF_GRID_2_STOCK           OG_U32(0x940038e2)
#define Z63_OG_AF_GRID_3_SITE            OG_U64(0x40f1aa7c)
#define Z63_OG_AF_GRID_3_STOCK           OG_U32(0x9400370c)
#define Z63_OG_AF_GRID_4_SITE            OG_U64(0x40f1ac60)
#define Z63_OG_AF_GRID_4_STOCK           OG_U32(0x94003693)
#define Z63_OG_AF_GRID_5_SITE            OG_U64(0x40f1ad44)
#define Z63_OG_AF_GRID_5_STOCK           OG_U32(0x9400365a)
#define Z63_OG_AF_GRID_6_SITE            OG_U64(0x40f1be68)
#define Z63_OG_AF_GRID_6_STOCK           OG_U32(0x94003211)
#define Z63_OG_AF_GRID_7_SITE            OG_U64(0x40f1c73c)
#define Z63_OG_AF_GRID_7_STOCK           OG_U32(0x94002fdc)
#define Z63_OG_AF_GRID_8_SITE            OG_U64(0x40f1c8a0)
#define Z63_OG_AF_GRID_8_STOCK           OG_U32(0x94002f83)
#define Z63_OG_AF_GRID_9_SITE            OG_U64(0x40f1d6b4)
#define Z63_OG_AF_GRID_9_STOCK           OG_U32(0x94002bfe)
#define Z63_OG_AF_GRID_10_SITE           OG_U64(0x40f1e9b0)
#define Z63_OG_AF_GRID_10_STOCK          OG_U32(0x9400273f)
#define Z63_OG_AF_GRID_11_SITE           OG_U64(0x40f1fa28)
#define Z63_OG_AF_GRID_11_STOCK          OG_U32(0x94002321)
#define Z63_OG_AF_GRID_12_SITE           OG_U64(0x40f1fb44)
#define Z63_OG_AF_GRID_12_STOCK          OG_U32(0x940022da)
#define Z63_OG_AF_ZOOM_0_SITE            OG_U64(0x4048eec0)
#define Z63_OG_AF_ZOOM_0_STOCK           OG_U32(0x97fdc384)
#define Z63_OG_AF_ZOOM_1_SITE            OG_U64(0x4048f0dc)
#define Z63_OG_AF_ZOOM_1_STOCK           OG_U32(0x97fdc2fd)
#define Z63_OG_AF_ZOOM_2_SITE            OG_U64(0x4048fa8c)
#define Z63_OG_AF_ZOOM_2_STOCK           OG_U32(0x97fdc091)
#define Z63_OG_AF_ZOOM_3_SITE            OG_U64(0x404905d8)
#define Z63_OG_AF_ZOOM_3_STOCK           OG_U32(0x97fdbdbe)
#define Z63_OG_AF_ZOOM_4_SITE            OG_U64(0x40429bec)
#define Z63_OG_AF_ZOOM_4_STOCK           OG_U32(0x97ff5839)
#define Z63_OG_AF_BOUNDS_0_SITE          OG_U64(0x403970ec)
#define Z63_OG_AF_BOUNDS_0_STOCK         OG_U32(0x940000ae)
#define Z63_OG_AF_BOUNDS_1_SITE          OG_U64(0x4042500c)
#define Z63_OG_AF_BOUNDS_1_STOCK         OG_U32(0x97fdc8e6)
#define Z63_OG_AF_DISPLAY_SITE           OG_U64(0x41058894)
#define Z63_OG_AF_DISPLAY_STOCK          OG_U32(0x9400085f)
#define Z63_OG_AF_LIT_SITE               OG_U64(0x40f14e98)
#define Z63_OG_AF_LIT_STOCK              OG_U32(0x94000471)

#endif
