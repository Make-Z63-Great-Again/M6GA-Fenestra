/* PIE-safe AArch64 trampolines for camera.sensor.black_level v1 on Z6III C2.01.
 * Every exit back to NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP) so DDR Port placement >24 GiB from NOR never overflows b/bl.
 *
 * Route sites (11 total: 1 tail B + 10 call BL):
 *   Z63_BL_GAIN_SITE      (tail) -> fx_z63_blacklevel_gain
 *   Z63_BL_PUBLISH_SITE   (call) -> fx_z63_blacklevel_publish
 *   Z63_BL_PASS_SITE      (call) -> fx_z63_blacklevel_pass
 *   Z63_BL_START0_SITE    (call) -> fx_z63_blacklevel_start
 *   Z63_BL_START1_SITE    (call) -> fx_z63_blacklevel_start
 *   Z63_BL_CAPTURE_SITE   (call) -> fx_z63_blacklevel_capture
 *   Z63_BL_ROW_SHOW_SITE  (call) -> fx_z63_bl_menu_row_show
 *   Z63_BL_ROW_VALUE_SITE (call) -> fx_z63_bl_menu_row_value
 *   Z63_BL_OFFSET_SITE    (call) -> fx_z63_bl_menu_offset
 *   Z63_BL_ADDABLE0_SITE  (call) -> fx_z63_bl_menu_addable
 *   Z63_BL_ADDABLE1_SITE  (call) -> fx_z63_bl_menu_addable */
#include "blacklevel_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

.macro BL_STOCK_TRAMP name, target
.p2align 2
.global \name
.type \name,%function
\name:
    PIE_JUMP \target
.size \name, .-\name
.endm

BL_STOCK_TRAMP fx_z63_bl_stock_gain,      Z63_BL_STOCK_GAIN
BL_STOCK_TRAMP fx_z63_bl_stock_send,      Z63_BL_STOCK_SEND
BL_STOCK_TRAMP fx_z63_bl_stock_publish,   Z63_BL_STOCK_PUBLISH
BL_STOCK_TRAMP fx_z63_bl_stock_pass,      Z63_BL_STOCK_PASS
BL_STOCK_TRAMP fx_z63_bl_stock_dispatch,  Z63_BL_STOCK_DISPATCH
BL_STOCK_TRAMP fx_z63_bl_stock_row_state, Z63_BL_STOCK_ROW_STATE
BL_STOCK_TRAMP fx_z63_bl_stock_row_value, Z63_BL_STOCK_ROW_VALUE
BL_STOCK_TRAMP fx_z63_bl_stock_cs_offset, Z63_BL_STOCK_CS_OFFSET
BL_STOCK_TRAMP fx_z63_bl_stock_addable,   Z63_BL_STOCK_ADDABLE
