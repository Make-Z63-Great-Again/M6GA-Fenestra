#ifndef FENESTRA_Z63_RAW_PRECAPTURE_H
#define FENESTRA_Z63_RAW_PRECAPTURE_H

#include <stdint.h>
#include "precapture_ring.h"

#define FX_Z63_RAW_PRECAPTURE_FEATURE_ID "raw_precapture"
#define FX_Z63_PC_KEY_RELEASE 0x2026u
#define FX_Z63_PC_KEY_QUALITY 0x06000502u
#define FX_Z63_PC_KEY_COMPRESSION 0x06000507u
#define FX_Z63_PC_KEY_JPEG_TIER 0x06000503u /* Ordinary JPEG/HEIF tier 0..2. */
/* Stock HSFC quality combination: 3 = JPEG/HEIF only, RAW path off. */
#define FX_Z63_PC_COMBO_JPEG 3u

uint32_t fx_z63_raw_setting_get(uint32_t key);

int fx_z63_pc_selection(uint32_t release, uint32_t quality,
                        uint32_t compression, uint32_t *frame_mode);
/* The stock C15/C30 quality callbacks otherwise discard the RAW+JPEG tier
 * and star inputs. Read their saved setting shadow while they hold the
 * property lock. */
int fx_z63_pc_combo_enabled(uint32_t release, const volatile uint32_t *shadow);
uint32_t fx_z63_pc_hsfc(void);
/* UI effective-quality (0x2403) substitutes while the Port holds the HSFC
 * predicate open; they mirror the stock non-HSFC producer from the ordinary
 * quality keys so the i-menu tile and LiveView badge show the real selection. */
uint32_t fx_z63_pc_quality_read(uint32_t key);
int32_t fx_z63_pc_quality_batch(const uint32_t *keys, int32_t *values, uint32_t count);
/* Pure quality-combination state machine mirroring the stock effective
 * value callback at 0x40ec1dbc: an active HSFC forces combination 3,
 * otherwise the caller's candidate passes through unchanged. */
uint32_t fx_z63_pc_combo(uint32_t hsfc, uint32_t candidate);
/* Leaving HSFC (release mode outside 3..6) must restore the stock
 * combination; nonzero means the restore transition is required. */
int fx_z63_pc_exit_restore_needed(uint32_t release, uint32_t effective);

uint64_t fx_z63_pc_mark(uint64_t req, uint64_t ids, uint64_t q,
                        uint64_t a3, uint64_t a4, uint64_t a5,
                        uint64_t a6, uint64_t a7);
uint64_t fx_z63_pc_keep(uint64_t strip, uint64_t frame, uint64_t slot);
uint64_t fx_z63_pc_restore(uint64_t slot, uint64_t frame);
uint64_t fx_z63_pc_fill(uint64_t kind, uint64_t frame, uint64_t y,
                        uint64_t a3, uint64_t a4, uint64_t entry,
                        uint64_t a6, uint64_t a7);

/* Strip keep-alive ledger accessors. The ledger lives in the Port
 * state so a master-switch toggle mid-burst cannot orphan a pin. */
FxZ63PcRing *fx_z63_pc_ring(void);

#endif
