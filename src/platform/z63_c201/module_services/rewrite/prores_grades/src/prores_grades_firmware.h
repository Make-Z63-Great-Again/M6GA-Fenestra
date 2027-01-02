/* Every Z6III C2.01 address, value and instruction word of the ProRes 422 grades
 * feature. "PC" = read in the stock image by the PC session on 2026-12-24, by
 * disassembly only, nothing was run; the confidence it gave is in brackets.
 * "spec" = section 4 of the spec. Also read by the assembler. */
#ifndef RWPR_FIRMWARE_H
#define RWPR_FIRMWARE_H

/* One line per group. While any of the first six is 0, non-HQ grades report
 * "not available" and no firmware address is read or written.
 * Set to 1 only after the matching rows of 待核对.md are done. */
#ifndef RWPR_FACT_ENCODER_FIELD_VERIFIED
#define RWPR_FACT_ENCODER_FIELD_VERIFIED 1  /* PC [medium to high]: the grade field reaches the encoder unchanged */
#endif
#ifndef RWPR_FACT_START_SITE_VERIFIED
#define RWPR_FACT_START_SITE_VERIFIED 1     /* PC [high]: the store, its registers, the instruction after it */
#endif
#ifndef RWPR_FACT_DESCRIPTION_VERIFIED
#define RWPR_FACT_DESCRIPTION_VERIFIED 1    /* PC [medium to high]: template, buffer, signature, the recording caller */
#endif
#ifndef RWPR_FACT_ORDER_VERIFIED
/* PC [high]: grade stored 0x40D22AE4, copied 0x40CB3D7C, read by the encoder 0x40CB42F8,
 * description written 0x40D1B770 (first after 3 frames, then once per group), copy
 * cleared 0x40CB4A3C, stored grade cleared 0x40D23B84 (error path: medium). */
#define RWPR_FACT_ORDER_VERIFIED 1
#endif
#ifndef RWPR_FACT_PHASE_VERIFIED
/* test_ms_recording_state and test_ms_video_rate_replay cover PREPARE through MOV drain. */
#define RWPR_FACT_PHASE_VERIFIED 1
#endif
#ifndef RWPR_FACT_FRAME_CAP_VERIFIED
/* PC 2026-12-24 round 4: a recording is stopped the normal way by its length in time first
 * (0x40D245E0, stop reason 2), 0x40D23620 takes no frames from 1000 ms after that, and the
 * frame limit 0x40D25BCC only drops frames still under way after the stop [instructions
 * high, the whole medium-high; not recorded on a camera]. The length comes from the stock
 * rate row, so a smaller grade stops as early as HQ would; it does not lose frames. */
#define RWPR_FACT_FRAME_CAP_VERIFIED 1
#endif
#ifndef RWPR_FACT_RATE_USE_VERIFIED
/* Rate side only. PC [high]: the row gives the remaining time 0x40CA30D8, the start check
 * 0x407597D4 / 0x40D200BC, the longest time 0x40D245E0 and the frame limit 0x40D25BCC, so a
 * new rate for the display alone would promise more than can be recorded. Round 4 [high]:
 * nobody calls 0x40D22204, and the copy of 0x40D20DD8 only answers a computer's question
 * for property 0xDE9C. Open: whether the longest time and the frame limit may grow (Proxy:
 * nearly five times), that is, which memory or index they protect; and the timed mode
 * 0x40CA3128 / 0x407565E4 [medium]. Until then every user keeps the HQ rate: a clip in a
 * smaller grade ends after the time HQ would have had, with card space left. */
#define RWPR_FACT_RATE_USE_VERIFIED 0
#endif

/* ---- encoder start ---- */
/* PC [high]: ProRes 422 and ProRes RAW share one store of the grade,
 *   0x40D22AE4  str w8, [x9]      w8 = 0 for 422 HQ, 4 for RAW; x9 = the grade field
 *   0x40D22AE8  mov x8, x24       so w8 is not used again after the store
 * It is the only store to the field. Other formats jump from 0x40D229AC straight
 * to 0x40D22AE8 and never pass it. */
#define RWPR_START_SITE           0x40D22AE4
#define RWPR_START_WORD           0xB9000128
#define RWPR_START_DISPLACED      str w8, [x9]
#define RWPR_START_RESUME         0x40D22AE8
#define RWPR_START_RESUME_WORD    0xAA1803E8
#define RWPR_START_GRADE_REGISTER 8
#define RWPR_START_FIELD_REGISTER 9
#define RWPR_ENCODER_GRADE_FIELD  0xA03324DF4 /* PC: 32 bit, start parameter */
#define RWPR_ENCODER_GRADE_STOCK  0           /* PC: 422 as stock starts it */
/* PC [medium to high]: the encoder takes the grade from this copy (0x40CB42F8).
 * Cleared when the encoder stops or is initialised, not when the grade is taken. */
#define RWPR_ENCODER_GRADE_COPY   0xA030585A0
#define RWPR_COPY_CALL            0x40CB3D7C
#define RWPR_COPY_CALL_WORD       0x94261E11
#define RWPR_GRADE_LOAD           0x40CB42F8
#define RWPR_GRADE_LOAD_WORD      0xB9400116
#define RWPR_DISPATCH_CALL        0x40CB451C
#define RWPR_DISPATCH_CALL_WORD   0x97FECBCA
/* The encoder normalizes its start copy before both frame dispatchers read this byte. */
#define RWPR_DISPATCH_GRADE       0xA03059CEC

/* ---- ProRes 422 MOV video description ---- */
#define RWPR_DESCRIBE_FUNCTION    0x40CEFC9C  /* spec and PC */
#define RWPR_DESCRIBE_ENTRY_WORD  0xD10103FF  /* PC */
/* PC [medium to high]: this caller writes a recording. The two others, 0x403526FC
 * and 0x40D1F064, wrap an existing file again; they stay stock. */
#define RWPR_DESCRIBE_CALL        0x40D1B770
/* PC [high]: the only argument is an object; the 86 bytes go to the buffer it
 * points to here, and are not yet in the file on return. Returns w0. It reads the
 * pointer once and never writes it. What it leaves there is longer than the
 * template: 0x70 bytes, plus colour and gamma atoms when present. */
#define RWPR_DESCRIBE_BUFFER      0x248
#define RWPR_TEMPLATE             0x42B7145A  /* PC: 86 read-only bytes, as in spec 6.1 */
#ifndef RWPR_TEMPLATE_CRC32                   /* host tests use a made-up template */
#define RWPR_TEMPLATE_CRC32       0x6175DEF9  /* PC */
#endif

/* ---- ProRes 422 / LT / Proxy in-camera playback FourCC whitelist ---- */
#define RWPR_PLAYBACK_SITE        0x40CEB2C4  /* mov w8, #0x7267; before the FourCC compare */
#define RWPR_PLAYBACK_STOCK       0x528E4CE8
#define RWPR_PLAYBACK_RESUME      0x40CEB2C8

#ifndef __ASSEMBLER__
#define RWPR_WRITER_FACTS_VERIFIED (RWPR_FACT_ENCODER_FIELD_VERIFIED && RWPR_FACT_START_SITE_VERIFIED && \
                                    RWPR_FACT_DESCRIPTION_VERIFIED && RWPR_FACT_ORDER_VERIFIED && \
                                    RWPR_FACT_PHASE_VERIFIED && RWPR_FACT_FRAME_CAP_VERIFIED)
#endif
#endif
