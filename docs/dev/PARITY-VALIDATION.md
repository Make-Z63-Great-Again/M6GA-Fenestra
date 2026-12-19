# Upstream parity validation matrix

Depends on V4 source PR from session ctx_2c04714e4f80 and PR #1 c201-native review. This is offline evidence, not physical-camera acceptance.

| Group | Reused implementation | Required evidence | Current result |
|---|---|---|---|
| Module switches + native resident | include/fenestra_switches.h, core/extension_gate/fenestra_switches.c, src/native_modules.c, src/resident_native.c | MODULES.CFG default-off/readback, PR #1 binding review, package, hook audit, coldboot phase 4 | Static implementation present. Runtime persistence and PR dependency review pending. |
| USB Debug + fenestra-devtools | src/z63_debug_protocol.c, src/platform/z63_c201/debug_bridge.c, modules/debug_bridge, host CLI | op 9/10/11, capacity boundaries, default-off/read-only, package and coldboot | Sources present. Cross-platform execution and capacity cases pending. |
| Slot 0 multi-camera card | src/card_boot_entry.c, src/platform/z63_c201/storage_paths.h | A: only, B: never scanned, TAG6 selection, stock fallback | Card boot paths present. Dedicated slot tests pending. |
| Card-backed virtual NVM | src/nvm_guard.c, src/nvm_virtual.c | A/B CRC-32, replay, Volatile downgrade, Clear, no internal NVM write | Static implementation present. Failure-injection tests pending. |
| Core/Port separation | src/core_port.c, include/fenestra_core_port.h, host/build_card_fenestra.py | ABI identity, compatibility, Core-only update, stock fallback | ABI validation present. Compatibility replay pending. |

## Package gate

Package: C:/WorkSpace/Z63-Ultra/out/w1-upstream-parity-card. hook-audit PASS. qemu-coldboot PASS with phase=4, stage=8, result=0, ready=4.52s, worker_count=3, journal=2. BOOTDIAG was not written. No physical camera, card, Flash, NOR, NAND, or NVM write was performed.
