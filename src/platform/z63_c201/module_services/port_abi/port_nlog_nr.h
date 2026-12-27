/* "z63.nlog_nr" version 2 ABI for Nikon Z6III C2.01.
 * Matches M6GA-Plugins/plugins/nlog_nr/include/fenestra_z63_sdk.h and
 * origin/thin-all-20261223 wire contract. */
#ifndef PORT_NLOG_NR_H
#define PORT_NLOG_NR_H

#include <stdint.h>
#include "fenestra_platform.h"

#define FX_Z63_NLOG_NR_BINDING "z63.nlog_nr"
#define FX_Z63_NLOG_NR_VERSION 2u

enum {
    FX_Z63_NLOG_NR_CONFIGURE = 0u,
    FX_Z63_NLOG_NR_TAKE_REQUEST = 1u
};

enum {
    FX_Z63_NLOG_NR_OFF = 0u,
    FX_Z63_NLOG_NR_LOW = 1u,
    FX_Z63_NLOG_NR_NORMAL = 2u,
    FX_Z63_NLOG_NR_HIGH = 3u,
    FX_Z63_NLOG_NR_COUNT = 4u
};

typedef struct {
    uint32_t active, r115_stock_result, r115_key0, r115_key1;
    uint32_t frame_tone, file_type_key, file_type0, file_type1;
    uint32_t level_key, level_count, rollback_level, rollback_valid;
    uint32_t mirror_allowed, mirror_selected, mirror_level, reserved;
} FxZ63NlogNrPlan;

_Static_assert(sizeof(FxZ63NlogNrPlan) == 64u, "Z63 N-Log NR plan ABI");

typedef struct {
    uint32_t allowed;
    uint32_t selected;
    uint32_t level;
} FxZ63NlogNrMirror;

uint32_t fx_z63_nlog_nr_r115(uint32_t key);
void fx_z63_nlog_nr_frame_c(uint64_t frame, uint64_t snap, uint32_t base);
int fx_z63_nlog_nr_apply(uint32_t level);
int fx_z63_nlog_nr_menu_level(uint32_t owner, uint32_t generation, uint32_t *level);
void fx_z63_nlog_nr_menu_changed(void);
FxResult fx_z63_nlog_nr_clear(void);
void fx_z63_nlog_nr_tick(void);
void fx_z63_nlog_nr_mirror_state(FxZ63NlogNrMirror *out);
uint32_t fx_z63_nlog_nr_routes_check(int32_t *detail);

#endif
