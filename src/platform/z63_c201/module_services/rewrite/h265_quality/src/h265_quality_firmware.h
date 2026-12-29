/* Every firmware fact of the H.265 rate feature (Z6III C2.01) is in this file.
 * "spec" = the spec gives it as compared with the image. "PC" = read in the stock
 * image by the PC session on 2026-12-24, by disassembly only, nothing was run; the
 * confidence it gave is in brackets. */
#ifndef H265_QUALITY_FIRMWARE_H
#define H265_QUALITY_FIRMWARE_H

/* H.265 rate table. Spec section 4. */
#define RWHQ_FW_TABLE 0x42AC02FCull
#define RWHQ_FW_ROWS 61u
#define RWHQ_FW_FIRST_H265_ROW 13u       /* selector fallback at 0, H.264 at 1..12 */
#define RWHQ_FW_ROW_BYTES 36u
#define RWHQ_FW_RATE_OFFSET 0x1Cu        /* target rate in the row, bit/s */

/* Only this selector caller passes its copy to the encoder configuration builder. */
#define RWHQ_FW_ENCODER_CALL 0x402FD5ACull
#define RWHQ_FW_ENCODER_CALL_WORD 0x97FFFA2Eu
#define RWHQ_FW_ENCODER_CALL_RETURN (RWHQ_FW_ENCODER_CALL + 4u)

/* C2.01: the two reads of the copied rate and the encoder channel submission. */
#define RWHQ_FW_PREFLIGHT_LOAD 0x402FD658ull
#define RWHQ_FW_PREFLIGHT_LOAD_WORD 0xB9412FEAu
#define RWHQ_FW_CONFIG_LOAD 0x402FFECCull
#define RWHQ_FW_CONFIG_LOAD_WORD 0xB9401E8Bu
#define RWHQ_FW_CHANNEL_COPY 0x40C38190ull
#define RWHQ_FW_CHANNEL_COPY_WORD 0x94280D0Cu

/* The patched place, only used by the route files (接入点.json, hooks.json):
 *   0x402FBFCC  0x144CFD7D  B 0x4163B5C0   last instruction of the row selector
 * PC [high]: x0 = caller's buffer, x1 = row in RWHQ_FW_TABLE, length 36, stack
 * untouched, no other way out; 0x4163B5C0(to, from, bytes) returns `to`. */

/* Remaining-time display path (0x4075E8C8 -> 0x4075E990 -> 0x40D07610) is the only caller
 * of 0x40D07664. Wrapping only this call keeps time-to-capacity reverse math
 * (0x40D076F8), frame/timed estimates (0x40D077FC) and buffer sizing stock. */
#define RWHQ_FW_DISPLAY_CALL 0x40D07664ull
#define RWHQ_FW_DISPLAY_RATE_FN 0x40D08C50
#define RWHQ_FW_DISPLAY_CALL_WORD 0x9400057Bu
#define RWHQ_FW_CAPACITY_SELECTOR 0x402FBE64ull

/* The one caller of the selector that sizes buffers: 0x402FCD78 bl 0x402FBE64.
 * PC: it takes the row for that purpose; when it does so was not found. The word is
 * computed from the two addresses; it is compared on the camera before use. The
 * selector leaves by a branch with the stack restored [high], so at the patched place
 * the return address is still that of the selector's caller.
 * PC 2026-12-24 round 4: two sizes are worked out from a table rate. The one of 0x40C375BC
 * is not read while recording, whose output buffer has a fixed size [high]; the one of
 * 0x40C38B90 is for playback decoding [medium-high]. Which of the two gets the row of this
 * call was not said, so the call keeps the stock rate. */
#define RWHQ_FW_BUFFER_CALL 0x402FCD78ull
#define RWHQ_FW_BUFFER_CALL_WORD 0x97FFFC3Bu
#define RWHQ_FW_BUFFER_CALL_RETURN 0x402FCD7Cull

/* The frame accounting code divides by 800 or 400 based on the submitted
 * channel rate (bps / 1200). The second classification uses the unchanged
 * buffer selector row (bps / 1000). Neither is a minimum encoder target.
 * Keep the old bounds available for unverified builds and unknown profiles. */
#define RWHQ_FW_FRAME_COMPARE 0x402FF298ull
#define RWHQ_FW_FRAME_COMPARE_WORD 0x711D493Fu
#define RWHQ_FW_FRAME_SELECT 0x402FF2A0ull
#define RWHQ_FW_FRAME_SELECT_WORD 0x1A888148u
#define RWHQ_FW_BUFFER_RATE_LOAD 0x402FCF78ull
#define RWHQ_FW_BUFFER_RATE_LOAD_WORD 0xB9407FE8u
#define RWHQ_FW_BUFFER_SELECT 0x402FBAACull
#define RWHQ_FW_BUFFER_SELECT_WORD 0x1A888502u
#define RWHQ_FW_CLASS_LIMIT_FRAME 288000000u
#define RWHQ_FW_CLASS_LIMIT_REGISTER 240000000u

/* Change a line to 1 once its group in 待核对.md is done. While one of the first
 * three is 0 the camera records exactly as stock. */
#ifndef RWHQ_FACT_ROW_COPY_VERIFIED      /* PC [high]: registers at the site, the copy function */
#define RWHQ_FACT_ROW_COPY_VERIFIED 1
#endif
/* test_ms_video_rate_replay follows the encoder row through preflight, fixed
 * allocation and channel copy. Frame loss and output quality still need hardware. */
#ifndef RWHQ_FACT_RATE_USERS_VERIFIED
#define RWHQ_FACT_RATE_USERS_VERIFIED 1
#endif
/* test_ms_recording_state follows both start paths to PREPARE before encoder setup. */
#ifndef RWHQ_FACT_SESSION_VERIFIED
#define RWHQ_FACT_SESSION_VERIFIED 1
#endif
/* Only the C2.01 encoder copy may follow the native frame classification.
 * This covers the data flow, not sustained encoder performance or playback. */
#ifndef RWHQ_FACT_RATE_CLASS_VERIFIED
#define RWHQ_FACT_RATE_CLASS_VERIFIED (RWHQ_FACT_ROW_COPY_VERIFIED && RWHQ_FACT_RATE_USERS_VERIFIED && RWHQ_FACT_SESSION_VERIFIED)
#endif
/* PC 2026-12-24 round 4 [medium-high]: playback decoding sizes a buffer by a table rate
 * (0x40C38B90). With a lower rate it may be too small for a file recorded at the full rate,
 * and which of the six reads of a row feeds it is not known. So while this is 0, rows read
 * outside a recording stay stock; the remaining time shown before a recording is then the
 * stock one. Set it to 1 once that read is known and is the one at RWHQ_FW_BUFFER_CALL, or
 * has been excluded in the same way. */
#ifndef RWHQ_FACT_IDLE_ROWS_VERIFIED
#define RWHQ_FACT_IDLE_ROWS_VERIFIED 0
#endif
#endif
