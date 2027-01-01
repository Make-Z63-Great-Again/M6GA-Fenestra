/* "camera.sensor.black_level" version 1 ABI for Nikon Z6III C2.01.
 * Matches M6GA-Plugins/plugins/blacklevel/include/fenestra_z63_sdk.h and
 * origin/thin-all-20261223 wire contract. */
#ifndef PORT_BLACKLEVEL_H
#define PORT_BLACKLEVEL_H

#include <stdint.h>

#define FX_Z63_BLACKLEVEL_BINDING   "camera.sensor.black_level"
#define FX_Z63_BLACKLEVEL_VERSION   1u
#define FX_Z63_BLACKLEVEL_SEND_NONE 0u
#define FX_Z63_BLACKLEVEL_SEND_FAST 1u
#define FX_Z63_BLACKLEVEL_SEND_SLOW 2u

enum {
    FX_Z63_BLACKLEVEL_STATUS = 0u,
    FX_Z63_BLACKLEVEL_SET    = 1u,
    FX_Z63_BLACKLEVEL_CLEAR  = 2u,
    FX_Z63_BLACKLEVEL_STILLS = 3u,
};

typedef struct {
    uint32_t value, reserved;
} FxZ63BlacklevelChoice;

typedef struct {
    uint32_t revision, active;
    uint32_t mode_first, mode_last, mode_inhibit_mask, mode_inhibit_allowed;
    uint32_t capture_inhibit_mask, capture_inhibit_allowed;
    uint32_t gain_action, publish_action, pass_action, start_action, capture_action;
    uint32_t publish_selector, publish_step_blocked;
    uint32_t publish_flags_mask, publish_flags_blocked;
    uint32_t publish_skip_mask, publish_skip_blocked;
    uint32_t publish_aux_mask, publish_aux_blocked;
    uint32_t pass_step_before, pass_step_after;
    uint32_t fast_packet, slow_packet, lens_word;
    uint32_t row_hide_limit, row_value_id, row_value_widget;
    uint32_t offset_group, offset_from, offset_to, blocked_code;
} FxZ63BlacklevelSet;

typedef struct {
    uint32_t revision, active, writable, stills_opt_in;
} FxZ63BlacklevelStatus;

_Static_assert(sizeof(FxZ63BlacklevelSet) == 132u, "Z63 blacklevel set ABI");
_Static_assert(sizeof(FxZ63BlacklevelStatus) == 16u, "Z63 blacklevel status ABI");
_Static_assert(sizeof(FxZ63BlacklevelChoice) == 8u, "Z63 blacklevel choice ABI");

void fx_z63_blacklevel_clear_policy(void);
void fx_z63_blacklevel_set_monitor_cb(int (*cb)(uint64_t window));
uint32_t fx_z63_blacklevel_gain(uint32_t type, uint64_t ctx);
uint32_t fx_z63_blacklevel_publish(uint32_t sel, uint32_t flags);
uint32_t fx_z63_blacklevel_pass(void);
uint32_t fx_z63_blacklevel_start(uint32_t type, uint64_t ctx);
uint32_t fx_z63_blacklevel_capture(uint32_t type, uint64_t ctx);
uint64_t fx_z63_bl_menu_row_show(uint64_t window, uint32_t index, uint32_t state);
void *fx_z63_bl_menu_row_value(uint64_t window, uint32_t id, uint32_t widget);
void fx_z63_bl_menu_offset(uint32_t group, uint32_t offset);
uint32_t fx_z63_bl_menu_addable(uint32_t code);
uint32_t fx_z63_blacklevel_routes_check(int32_t *detail);

#endif
