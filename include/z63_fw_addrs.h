#ifndef Z63_FW_ADDRS_H
#define Z63_FW_ADDRS_H

/*
 * Nikon Z6III C2.01 EG firmware virtual addresses (VA = file_offset + 0x40160000).
 * All addresses are verified against unpacked Z6III C2.01 EG firmware.
 */

#define Z63_FW_VERSION             201u
#define Z63_FW_TAG                 "C2.01"

#ifndef Z63_UI_ZH
  #define Z63_UI_ZH                1
#endif

/* Gyro / e-VR msg10 / Video filename / 90 kHz PTS */
#define Z63_VA_EVR_MSG10           0x4102533CULL
#define Z63_VA_EVR_MSG10_CONT      0x41025340ULL
#define Z63_VA_EVR_MSG10_OK        0x41025464ULL /* b #0x41025488 (0x14000009) after msg10 payload copied */
#define Z63_VA_EVR_MSG10_OK_CONT   0x41025488ULL
#define Z63_VA_DCF_NAME_ENTRY      0x408BC474ULL
#define Z63_VA_DCF_DIR_WRAP        0x408BCE90ULL /* stp x30, x19, [sp, #-0x10]! (0xA9BF4FFE) */
#define Z63_VA_DCF_DIR_CONT        0x408BCE94ULL
#define Z63_VA_PTS_ACCUM           0x40C461C8ULL
#define Z63_VA_PTS_WRITE           0x40C4563CULL
#define Z63_VA_MOVIE_REC_STATE     0x0A03D857E0ULL /* 0=idle, 1=starting, 2=live, 3=stopping */

/* C2.01 OS file service primitives (verified in NLoader profile 2.01.toml) */
#define Z63_VA_FS_OPEN             0x402E3674ULL
#define Z63_VA_FS_CLOSE            0x402E36D4ULL
#define Z63_VA_FS_WRITE            0x402E37E0ULL
#define Z63_FS_OPEN_WRITE_CREATE   0x301u
#define Z63_FS_ATTR_NORMAL         0x20u

/* Display / OSD */
#define Z63_VA_JPEG_CB_REG         0x4074C21CULL
#define Z63_VA_DISPLAY_LOOP        0x4074B900ULL

/* C2.01 Tier 2 W2 Zero Caves (strictly after Z63P201 0x41680000..0x416E0140) */
#define Z63_VA_R3D_CAVE            0x416F0000ULL
#define Z63_VA_LOG3G10_CAVE        0x416F1000ULL
#define Z63_VA_NRAW_TIER_CAVE      0x416F2000ULL

/* C2.01 R3D NE (#12) sites */
#define Z63_VA_R3D_NAME_TABLE      0x4408A060ULL
#define Z63_VA_R3D_NAME_PTR_BLK    0x40519A20ULL
#define Z63_VA_R3D_NAME_COUNT      0x40519A44ULL
#define Z63_VA_R3D_MENU_COND       0x403B3D0CULL
#define Z63_VA_R3D_SETTER_CMP1     0x406DDC14ULL
#define Z63_VA_R3D_SETTER_CMP2     0x406DDC38ULL
#define Z63_VA_R3D_TENC_ENTRY      0x40E99364ULL
#define Z63_VA_R3D_TENC_NRAW_CONT  0x40E99374ULL
#define Z63_VA_R3D_TENC_DEF3       0x40E9938CULL
#define Z63_VA_R3D_APP1_BOUND      0x40761CD0ULL
#define Z63_VA_R3D_APP1_LDR        0x40761D14ULL
#define Z63_VA_R3D_APP1_BACK       0x40761D18ULL
#define Z63_VA_R3D_APP2_BOUND      0x407618ECULL
#define Z63_VA_R3D_APP2_LDR        0x40761944ULL
#define Z63_VA_R3D_APP2_BACK       0x40761948ULL
#define Z63_VA_R3D_APPD_BOUND      0x40762658ULL
#define Z63_VA_R3D_APPD_LDRB       0x40762674ULL
#define Z63_VA_R3D_APPD_BACK       0x40762678ULL
#define Z63_VA_R3D_SVC_PATCH       0x40D1B764ULL
#define Z63_VA_R3D_SVC_TYPE0       0x40D1B768ULL
#define Z63_VA_R3D_SVC_NRAW        0x40D1B814ULL
#define Z63_VA_R3D_SVC_SKIP        0x40D1BA1CULL
#define Z63_VA_R3D_WRITER_GATE     0x40CF003CULL
#define Z63_VA_R3D_WRITER_TPL_BLK  0x40CF007CULL
#define Z63_VA_R3D_WRITER_JOIN     0x40CF00F8ULL
#define Z63_VA_R3D_DCF_ENTRY       0x408BC518ULL
#define Z63_VA_R3D_DCF_REJOIN      0x408BC520ULL
#define Z63_VA_R3D_FOURCC_BEQ      0x40CEB32CULL
#define Z63_VA_R3D_FOURCC_NEXT     0x40CEB330ULL
#define Z63_VA_R3D_FOURCC_NRAW     0x40CEB370ULL
#define Z63_VA_R3D_FOURCC_JOIN     0x40CEB380ULL
#define Z63_VA_R3D_CONT_BOUND      0x4035268CULL
#define Z63_VA_R3D_CONT_LDRB       0x403526A8ULL
#define Z63_VA_R3D_CONT_BACK       0x403526ACULL
#define Z63_VA_R3D_TEMPLATE_NRAW   0x42B71590ULL

/* C2.01 H.265 Log3G10 (#13) sites.
 * Minimal 3-site bl-memcpy curve swap (keeps stock N-Log template/PCID/colr):
 *   - 0x411272D0: bl memcpy for slot 1 (+0xbe6) inside 0x41127250; swaps x1,
 *     x22, x19, x20 when x1 == 0xA029E93CC (stock N-Log row 0).
 *   - 0x411216B4 / 0x411258D4: bl memcpy for seventh slot (+0x16a2); swaps x1
 *     when x1 == 0xA029EA808 (stock N-Log row 1). */
#define Z63_VA_LOG3G10_RGB_COPY    0x411272D0ULL
#define Z63_VA_LOG3G10_NLOG_ROW0   0xA029E93CCULL
#define Z63_VA_LOG3G10_PC_ID       0xA029988F4ULL
#define Z63_VA_LOG3G10_MEMCPY      0x4163B5C0ULL
#define Z63_VA_LOG3G10_TPL_NLOG    0x441D4464ULL
#define Z63_VA_LOG3G10_TPL_HLG     0x441D4574ULL
#define Z63_VA_LOG3G10_TONE_SITE   0x410A248CULL
#define Z63_VA_LOG3G10_TONE_BACK   0x410A2494ULL
#define Z63_VA_LOG3G10_MAP_ENTRY   0x410A47A0ULL
#define Z63_VA_LOG3G10_MAP_CONT    0x410A47A4ULL
#define Z63_VA_LOG3G10_TPL_SITE    0x410A1BE4ULL
#define Z63_VA_LOG3G10_TPL_BACK    0x410A1BFCULL
#define Z63_VA_LOG3G10_E4084_ENTRY 0x410A4084ULL
#define Z63_VA_LOG3G10_E4084_CONT  0x410A4088ULL
#define Z63_VA_LOG3G10_E2BE8_ENTRY 0x410A2BE8ULL
#define Z63_VA_LOG3G10_E2BE8_CONT  0x410A2BECULL
#define Z63_VA_LOG3G10_CURVE_ENTRY 0x41127250ULL
#define Z63_VA_LOG3G10_CURVE_CONT  0x41127254ULL
#define Z63_VA_LOG3G10_COLR_LEN    0x40CE95BCULL
#define Z63_VA_LOG3G10_COLR_LEN_C  0x40CE95C0ULL
#define Z63_VA_LOG3G10_COLR_ZERO   0x40CE95D8ULL
#define Z63_VA_LOG3G10_COLR_PAY    0x40CE9238ULL
#define Z63_VA_LOG3G10_COLR_PAY_C  0x40CE923CULL
/* Seventh curve slot (+0x16a2): the two caller memcpys that copy the stock
 * N-Log row into it right after bl 0x41127250 (0x41121670 / 0x41125890). */
#define Z63_VA_LOG3G10_NLG_A_ENTRY 0x411216B4ULL
#define Z63_VA_LOG3G10_NLG_B_ENTRY 0x411258D4ULL
#define Z63_VA_LOG3G10_NLG_ROW1    0xA029EA808ULL
/* M1 colour-matrix producer (0x4111CD60): record-only probe on the movk x13
 * that completes the stock gamut-row base 0xA029E8E06 (row = base + idx*0x12,
 * idx 2 = N-Log row) right before umaddl at 0x4111D130. The CCT table has
 * 11 rows of 0x12 bytes and the gain table 7 int16 scalars; all three live in
 * runtime RAM, so the probe is the only way to read their real values. */
#define Z63_VA_LOG3G10_GAMUT_ENTRY 0x4111D12CULL
#define Z63_VA_LOG3G10_GAMUT_BACK  0x4111D130ULL
#define Z63_VA_LOG3G10_GAMUT_BASE  0xA029E8E06ULL
#define Z63_VA_LOG3G10_CCT_BASE    0xA029E8D40ULL
#define Z63_VA_LOG3G10_GAIN_BASE   0xA029E8E4EULL

/* C2.01 N-RAW Bitrate Expansion (#15 Recipe B) & Safe Digital Crop (#14) sites */
#define Z63_VA_NRAW_FACTOR_MOV     0x40E99378ULL
#define Z63_VA_NRAW_ROW_STP        0x40D22258ULL
#define Z63_VA_NRAW_ROW_STR        0x40D2225CULL
#define Z63_VA_NRAW_ROW_EPILOG     0x40D22260ULL
#define Z63_VA_NRAW_ROW_TABLE      0x42B723B0ULL

/* C2.01 Priority-1 W2 Zero Caves (inside 0x416F0000..0x416F8000, after NRAW tier) */
#define Z63_VA_NRAW_CROP_CAVE      0x416F3000ULL
#define Z63_VA_OSD_OVERLAY_CAVE    0x416F4000ULL
#define Z63_VA_EVR_MSG10_CAVE      0x416F5000ULL
#define Z63_VA_GYRO_STATE_PTR      0x416F5100ULL /* 8-byte pointer to resident bg state */
#define Z63_VA_DCF_NAME_CAVE       0x416F5200ULL /* 0x100B DCF filename hook trampoline */
#define Z63_VA_UTF8_DECODE_CAVE    0x416F5300ULL /* 0x200B UTF-8 -> UTF-16LE decoder cave */

/* C2.01 UI Text Rendering & Font Style Mapping (UTF-8 -> UTF-16LE + fid=2) */
#define Z63_VA_TEXT_WIDEN_SITE     0x402F6A34ULL /* mov x10, x8 (0xAA0803EA) inside sub_402f69a0 */
#define Z63_VA_TEXT_WIDEN_CONT     0x402F6A48ULL /* ldr x0, [x19, #0xb8] resume target */
#define Z63_VA_STYLE_FID_SITE      0x404067BCULL /* mov w8, #0x12 (0x52800248); cmp w0, #0 (0x7100001F) */
#define Z63_VA_STYLE_FID_CONT      0x404067C8ULL /* resume after cinc w0, w8, ne */
#define Z63_VA_FONT_STYLE_CACHE    0x0A0342B2A0ULL /* 16-byte stride style->fid cache */

/* C2.01 Focus Peaking Menu Unlock (#16) */
#define Z63_VA_PEAKING_SHOW_W1     0x405168BCULL
#define Z63_VA_PEAKING_EN_W1       0x405168C8ULL

/* C2.01 Shooting Presets Get/Set Primitives (#17) */
#define Z63_VA_GET_SETTING         0x403FFCD0ULL
#define Z63_VA_SET_SETTING         0x403FFCD4ULL
#define Z63_KEY_PICTURE_CONTROL    0x05000590U
#define Z63_KEY_WB_MODE            0x07000510U
#define Z63_KEY_WB_SUB             0x07000528U
/* Ordinary image-quality type (RAM slot 0xA03F09CF8): 0 = RAW+JPEG, 1 = RAW, 3 = JPEG.
 * G11 RAW pre-capture reads this slot at the start of every C15/C30 burst. */
#define Z63_KEY_IMAGE_QUALITY      0x06000502U

/* C2.01 Image-quality UI / i-menu HSFC gate (#18). In C15/C30/C60/C120 HSFC modes the
 * predicate 0x403BDD94 forces the shooting menu, secondary screen, and i-menu strip/tile to
 * use the JPEG-only key 0x04000F64 (2 items: Fine/Norm) instead of 0x06000502 (13 items:
 * RAW / RAW+JPEG / JPEG). Each site is `bl 0x403BDD94`. */
#define Z63_VA_HSFC_PRED_FN        0x403BDD94ULL
/* Display fix: effective-quality key 0x2403 is forced to a JPEG value by the setting service in HSFC
 * modes, so UI readers (i-menu tile icon, live-view info bar) show FINE while 0x06000502 = RAW.
 * Keep 0x403FFCD0 stock (preserves z63_setting_verify_c201_io) and hook the specific UI 0x2403 paths:
 *   - QMENU_ICON & UI view helpers (0x404FE6D0 / 0x404EDFCC / 0x404EE0BC): bl 0x403FFCD0 -> bl cave_single
 *   - UI batch prop fetcher (0x406E8978 inside 0x406E8974, called only via 0x4040A8F8): bl 0x406D9B90 -> bl cave_batch */
#define Z63_VA_QMENU_ICON_READ     0x404FE6D0ULL /* bl 0x403FFCD0 (w0=0x2403) inside QMENU_ICON */
#define Z63_VA_VIEW_Q_READ_A       0x404EDFCCULL /* bl 0x403FFCD0 (w0=0x2403) inside 0x404EDFA8 */
#define Z63_VA_VIEW_Q_READ_B       0x404EE0BCULL /* bl 0x403FFCD0 (w0=0x2403) inside 0x404EE0A4 */
#define Z63_VA_UI_BATCH_GET_BL     0x406E8978ULL /* bl 0x406D9B90 inside 0x406E8974 (only 0x4040A8F8) */
#define Z63_VA_BATCH_GET_FN        0x406D9B90ULL /* stock batch getter veneer -> 0x41003D9C */
#define Z63_VA_QUALITY_DISP_CAVE   0x416F5800ULL /* 0x180 B cave, after UTF-8 decoder cave (0x416F5300..) */
#define Z63_VA_QMENU_GET           0x40500EC8ULL /* quality getter -> menu/global index */
#define Z63_VA_QMENU_SET           0x405057F0ULL /* quality setter (menu item step/commit) */
#define Z63_VA_QMENU_ICON          0x404FE6DCULL /* quality descriptor icon getter */
#define Z63_VA_QMENU_EVT_A         0x404795FCULL /* quality-change handler (context A) */
#define Z63_VA_QMENU_EVT_B         0x404AD31CULL /* quality-change handler (context B) */
#define Z63_VA_QMENU_SUB_SEL       0x404690C4ULL /* secondary quality strip select (0x42BA6790) */
#define Z63_VA_QMENU_SUB_UPD       0x40469188ULL /* secondary quality strip update (0x42BA6790) */
#define Z63_VA_QMENU_SUB_LIST      0x4046CD8CULL /* secondary quality list builder (0x42BA6520) */
#define Z63_VA_QMENU_SUB_ITEM      0x40475900ULL /* secondary quality widget ID (0x57 vs 0x58) */
#define Z63_VA_IMENU_Q_OPEN        0x404AA664ULL /* i-menu tile press -> descriptor 2 vs 3 */
#define Z63_VA_IMENU_Q_STRIP       0x404B8F48ULL /* i-menu quality strip builder (13 vs 2) */
#define Z63_VA_IMENU_Q_SEL         0x404BBB70ULL /* i-menu strip vtable select (0x42BAD820) */
#define Z63_VA_IMENU_Q_COMMIT      0x404BBBC4ULL /* i-menu strip vtable commit (0x42BAD820) */
#define Z63_VA_IMENU_Q_SYNC        0x404BBC64ULL /* i-menu strip vtable sync (0x42BAD820) */
#define Z63_VA_IMENU_Q_HINT        0x404BD044ULL /* i-menu case-4 hint/label formatter */
#define Z63_VA_IMENU_Q_TEXT        0x404BE044ULL /* i-menu case-4 active text formatter */
#define Z63_VA_IMENU_Q_IDX         0x404BF758ULL /* i-menu case-4 active index lookup */
#define Z63_VA_IMENU_Q_DETAIL      0x404BFB30ULL /* i-menu case-4 active item detail */
#define Z63_VA_IMENU_Q_STYLE       0x404C026CULL /* i-menu case-4 highlight/style */
#define Z63_VA_IMENU_Q_TILE_ICON   0x404F4E30ULL /* i-menu grid tile 0x57 icon refresh */

/* C2.01 LiveView Display Surface Overlay (#22) */
#define Z63_VA_LV_DISP_SUBMIT_BL   0x40E7AA14ULL
#define Z63_VA_DISP_DRV_SUBMIT     0x40CD94C4ULL
#define Z63_VA_DCACHE_CLEAN        0x40D321CCULL
#define Z63_VA_DCACHE_INV          0x40D32254ULL
#define Z63_VA_CACHE_FLUSH         0x40D322DCULL /* C2.01 dcache_clean_inv(x0=addr, w1=len); NOT 0x40CAB55C (DMA memset!) */

/* C2.01 GUI/HIF persistent heap (10 MiB pool, separate from NLoader pool) */
#define Z63_VA_GUI_MALLOC          0x40200BCCULL
#define Z63_VA_GUI_FREE            0x40200C1CULL

/* C2.01 EXPEED 7 IPU Subject-Detection Model Pool (PCNNP) & OS Mutexes */
#define Z63_VA_IPU_POOL_BASE_PTR   0x0A02FC43F0ULL
#define Z63_VA_IPU_DESC_PTR        0x0A02FC4470ULL
#define Z63_VA_IPU_LOAD_COUNT      0x0A02FC4478ULL
#define Z63_VA_IPU_MTX_SVC         0x0A02FC16C0ULL
#define Z63_VA_OS_MTX_UNLOCK       0x40D32F60ULL
#define Z63_VA_OS_MTX_LOCK         0x40D32F74ULL
#define Z63_VA_OS_MTX_TRYLOCK      0x40D32F98ULL
/*
 * Stock 0x40c9a708 lays out the ten model spans through pool+0x134c000,
 * and stock loader state 0x0e copies model 754 over the full span.
 */
#define Z63_IPU_POOL_MAX_BYTES     0x0134C000U
#define Z63_IPU_POOL_LO            0x0A00000000ULL
#define Z63_IPU_POOL_HI            0x0A20000000ULL

/* C2.01 Stock ROM PCNNP models (XIP read-only DRAM, 100% immutable backup) */
#define Z63_VA_PCNNP_700           0x42230000ULL /* People */
#define Z63_VA_PCNNP_740           0x42420000ULL /* Animal */
#define Z63_VA_PCNNP_744           0x42540000ULL /* Bird */
#define Z63_VA_PCNNP_750           0x426C0000ULL /* Vehicle */
#define Z63_VA_PCNNP_754           0x427E0000ULL /* Airplane */

#endif /* Z63_FW_ADDRS_H */
