/* Every Z6III C2.01 fact this feature uses.
 * "PC 2026-12-24 [..]" = read in the stock image by the PC session, disassembly only, with its confidence.
 * "spec" = the spec states it as checked by the maintainers. "unchecked" = see 待核对.md.
 * Also read by the assembler: plain numbers only outside the C part. */
#ifndef LOG_VIEW_ASSIST_FIRMWARE_H
#define LOG_VIEW_ASSIST_FIRMWARE_H

/* One switch per group of facts. While any that is needed is 0, everything stays stock. */
#ifndef RWVA_FACT_FULL_SITE_VERIFIED      /* place and registers in the function that selects all three tables */
#define RWVA_FACT_FULL_SITE_VERIFIED 1    /* PC 2026-12-24 [high] */
#endif
#ifndef RWVA_FACT_SKIP_RULE_VERIFIED      /* which values are compared to skip an upload, in both functions */
#define RWVA_FACT_SKIP_RULE_VERIFIED 1    /* PC 2026-12-24 [high] */
#endif
#ifndef RWVA_FACT_MATRIX_SITE_VERIFIED    /* matrix-only function: how the matrix is handed over at the hook place */
#define RWVA_FACT_MATRIX_SITE_VERIFIED 1  /* PC 2026-12-24 round 4 [high] */
#endif
#ifndef RWVA_FACT_FORCE_VERIFIED          /* changing "last uploaded" harms nobody and brings a full upload within
                                           * 0.3 s. Known, see RWVA_FW_INDEX_*: who uses the two bytes directly, how
                                           * often the upload functions run. Open: that both reach RWVA_FW_FULL_SITE
                                           * after the comparison, that the first does not return early in movie
                                           * view, and accesses to the bytes through a computed address */
#define RWVA_FACT_FORCE_VERIFIED 0
#endif
#ifndef RWVA_FACT_SCREEN_VERIFIED         /* variable that tells rear screen and viewfinder apart */
#define RWVA_FACT_SCREEN_VERIFIED 0
#endif
#ifndef RWVA_FACT_CURVE_A_VERIFIED        /* display hardware uses a replaced curve A; only method 1 needs it.
                                           * Only a camera can show it: set it to 1 for that test build. */
#define RWVA_FACT_CURVE_A_VERIFIED 0
#endif

/* Function 0x402D8F98 selects and reads the matrix and both curves. This is the later of its two joining
 * places (the other is 0x402D9060, whose registers are not known). Address and word: spec. The word is
 * ldr x21, [x9]  (not PC-relative).
 * Each register holds the address of a location that stores the record pointer, not the record.
 * PC 2026-12-24 [high]. The PC notes say "curve 1" and "curve 2"; that these are curve A and curve B is
 * tested on the stock records at run time, see RWVA_CURVE_A_RANGE. */
#define RWVA_FW_FULL_SITE           0x402D9078
#define RWVA_FW_FULL_SITE_WORD      0xF9400135
#define RWVA_FW_FULL_MATRIX_REG     9
#define RWVA_FW_FULL_CURVE_A_REG    20
#define RWVA_FW_FULL_CURVE_B_REG    19
/* Curve A counts to 1024, so all its node positions are below; curve B counts to 8192, its last stored
 * position is 7680. Spec section 4. */
#define RWVA_CURVE_A_RANGE          1024

/* Function 0x402D8E54 selects and reads the matrix alone, and runs only when a parameter has changed. Place
 * after its two paths have met; x19 holds the address of the location that stores the record pointer, and the
 * next instruction reads it. PC 2026-12-24 round 4 [high]. Address and word: spec. The word is
 * mov x8, #0x4e28  (not PC-relative). */
#define RWVA_FW_MATRIX_SITE         0x402D8EE4
#define RWVA_FW_MATRIX_SITE_WORD    0xD289C508
#define RWVA_FW_MATRIX_ONLY_REG     19

/* An upload is skipped only while four pairs are all unchanged: desc+4 / 0xA02FA5154, desc+0xA8 / 0xA02FA5158,
 * the pair below, 0xA02FA515C / 0xA02FA515D. Compared at 0x402D508C-0x402D50F0 (function 0x402D4E24) and
 * 0x402DDD5C-0x402DDDA0 (function 0x402DDB30, which uses only the last two pairs when its x0 is 0). So the pair
 * below counts in every case. New table contents or pointers alone never cause an upload.
 * PC 2026-12-24 [high]. One byte each: spec.
 * 0x402DDB30 runs once per display refresh, at least 60 times a second, and 0x402D4E24 once per new video
 * picture. PC round 4 [high].
 * PC round 4 [high, direct accesses only]: stock code writes nothing but 0, or a copy of the other byte, to
 * either. UPLOADED is read by the two comparisons alone (0x402D50C4, 0x402DDD78). NOW is also used as a table
 * row number without a range check, so this feature NEVER writes NOW. */
#define RWVA_FW_INDEX_NOW           0xA02FA4F9E
#define RWVA_FW_INDEX_UPLOADED      0xA02FA4FA1
/* 1 was never seen written. The spec's record groups have two entries each; unchecked. */
#define RWVA_FW_INDEX_COUNT         2

/* 32-bit, 0 rear screen, 1 viewfinder. Spec section 5, unchecked. */
#define RWVA_FW_SCREEN              0xA028104D0
#endif
