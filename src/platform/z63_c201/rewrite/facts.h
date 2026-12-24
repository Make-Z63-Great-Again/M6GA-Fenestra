/* Which facts of the rewritten features are taken as checked in this Port. Each feature's *_firmware.h explains the
 * names and has the default: a feature whose facts are not all checked stays locked, reports that it is unavailable
 * and leaves the camera as it is.
 *
 * FX_Z63_REWRITE_CAMERA_TEST (host/build_z63_card_port.py, FENESTRA_Z63_REWRITE_CAMERA_TEST=1) is for the build that
 * a camera test needs: it opens what only a camera can still show. Every line says why the stock image and the
 * emulator are not against it. Without it nothing here is opened. */
#ifndef FX_Z63_REWRITE_FACTS_H
#define FX_Z63_REWRITE_FACTS_H

#ifdef FX_Z63_REWRITE_CAMERA_TEST
/* recording_state.c follows the recorder task from before the encoder setup to the last file's close.
 * CAMERA: that the task behaves the same for a recording started with the button. */
#define RWHQ_FACT_SESSION_VERIFIED 1
#define RWPR_FACT_PHASE_VERIFIED 1
/* The level fits at 20 %, the recording buffer does not shrink with the rate. CAMERA: picture quality of the low
 * tiers, and a detailed scene at 20 % without lost frames. */
#define RWHQ_FACT_RATE_USERS_VERIFIED 1
/* Only 0 is ever written to the index in the stock image, and both upload functions run for every picture. */
#define RWVA_FACT_FORCE_VERIFIED 1
/* 0x402D8ECC picks the column of the stock table with it: 0 or 1. */
#define RWVA_FACT_SCREEN_VERIFIED 1
/* CAMERA: that the display uses a replaced curve A. The user LUT of this Port replaces it too. */
#define RWVA_FACT_CURVE_A_VERIFIED 1
#endif
/* Never opened here: RWHQ_FACT_RATE_CLASS_VERIFIED (some H.265 formats keep the stock rate),
 * RWHQ_FACT_IDLE_ROWS_VERIFIED (rows read outside a recording, so for playback, stay stock) and
 * RWPR_FACT_RATE_USE_VERIFIED (the remaining time is the one of ProRes HQ). */

#ifndef __ASSEMBLER__
#pragma clang diagnostic ignored "-Wsign-conversion"  /* the features are written for GCC's -Wall -Wextra */
#pragma clang diagnostic ignored "-Wconstant-logical-operand"  /* a lock that is still closed is a constant */
#include "fenestra.h"
/* Address the word at a feature's site branches to while the Port's route to `handler` is in place, else 0. */
uint64_t fx_z63_rewrite_entry(uint64_t handler);
#define RWPR_ADDRESS_OF(function) fx_z63_rewrite_entry((uint64_t)(uintptr_t)&(function))
#endif
#endif
