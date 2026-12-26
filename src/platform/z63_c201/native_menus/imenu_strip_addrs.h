/* Verified Nikon Z6III C2.01 addresses for Open Gate i-menu strip hooks.
 * All 9 route sites verified byte-for-byte against original Z6III C2.01 firmware
 * with zero overlap against targets/z63-c201-module-services.json.
 * All raw firmware hex addresses live solely in this header (R-ARCH-11). */
#ifndef FENESTRA_Z63_IMENU_STRIP_ADDRS_H
#define FENESTRA_Z63_IMENU_STRIP_ADDRS_H

#ifdef __ASSEMBLER__
#define IM_U64(x) x
#define IM_U32(x) x
#else
#include <stdint.h>
#define IM_U64(x) UINT64_C(x)
#define IM_U32(x) UINT32_C(x)
#endif

/* --- Strip dimensions --- */
#define Z63_IMENU_STOCK_COUNT           IM_U32(17)
#define Z63_IMENU_OG_EXTRA_COUNT        IM_U32(8)
#define Z63_IMENU_MAX_COUNT             IM_U32(25)
#define Z63_IMENU_TEXT_BASE             IM_U32(3319)

/* --- Stock i-menu RAM tables --- */
#define Z63_IM_STOCK_ICONS_HIGH         IM_U64(0x0a028c00ac)
#define Z63_IM_STOCK_ICONS_NORMAL       IM_U64(0x0a028c00ce)
#define Z63_IM_STOCK_LABELS             IM_U64(0x0a028c00f0)
#define Z63_IM_STOCK_CONDITIONS         IM_U64(0x43ac81b8)
#define Z63_IM_STRIP_OBJ                IM_U64(0x0a034826f8)
#define Z63_IM_STRIP_REC                IM_U64(0x0a03482d18)
#define Z63_IM_LABEL_LIST               IM_U64(0x0a03483cb8)

/* --- Expected stock sentinel label IDs --- */
#define Z63_IM_LABEL_FIRST_EXPECTED     IM_U32(2238)
#define Z63_IM_LABEL_LAST_EXPECTED      IM_U32(2254)

/* --- Stock NOR function targets --- */
#define Z63_IM_STOCK_STRIP              IM_U64(0x404c5e28)
#define Z63_IM_STOCK_LABELS_FN          IM_U64(0x404793e4)
#define Z63_IM_STOCK_MATCH              IM_U64(0x40506010)
#define Z63_IM_STOCK_PREV               IM_U64(0x40504c14)
#define Z63_IM_STOCK_NEXT               IM_U64(0x40504c88)
#define Z63_IM_STOCK_APPLY              IM_U64(0x403ffcec)
#define Z63_IM_STOCK_BIND               IM_U64(0x404054fc)
#define Z63_IM_STOCK_CLEAR              IM_U64(0x40405598)
#define Z63_IM_STOCK_SET                IM_U64(0x40409f44)
#define Z63_IM_STOCK_TEXT_STORE         IM_U64(0x404066c8)

/* --- Verified route sites (9 BL sites, all link=true, zero collisions) --- */
#define Z63_IM_SITE_STRIP               IM_U64(0x40480568)
#define Z63_IM_STOCK_INSN_STRIP         IM_U32(0x94011630)
#define Z63_IM_SITE_LABELS              IM_U64(0x40480570)
#define Z63_IM_STOCK_INSN_LABELS        IM_U32(0x97ffe39d)
#define Z63_IM_SITE_TITLE0              IM_U64(0x40486a04)
#define Z63_IM_STOCK_INSN_TITLE0        IM_U32(0x97fdfabe)
#define Z63_IM_SITE_TITLE1              IM_U64(0x40486a98)
#define Z63_IM_STOCK_INSN_TITLE1        IM_U32(0x97fdfa99)
#define Z63_IM_SITE_CUR                 IM_U64(0x40505d08)
#define Z63_IM_STOCK_INSN_CUR           IM_U32(0x940000c2)
#define Z63_IM_SITE_PREV                IM_U64(0x40505eb0)
#define Z63_IM_STOCK_INSN_PREV          IM_U32(0x97fffb59)
#define Z63_IM_SITE_NEXT                IM_U64(0x40505ec4)
#define Z63_IM_STOCK_INSN_NEXT          IM_U32(0x97fffb71)
#define Z63_IM_SITE_APPLY               IM_U64(0x40505f68)
#define Z63_IM_STOCK_INSN_APPLY         IM_U32(0x97fbe761)
#define Z63_IM_SITE_MATCH               IM_U64(0x40505f70)
#define Z63_IM_STOCK_INSN_MATCH         IM_U32(0x94000028)

#endif /* FENESTRA_Z63_IMENU_STRIP_ADDRS_H */
