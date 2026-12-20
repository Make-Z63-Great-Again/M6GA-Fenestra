# Z6III C2.01 Dehaze: visible switch, no Haze kernel

## Status

`dehaze` is catalog entry 32 (`Z63_FEATURE_DEHAZE`). It is visible in
`Settings > Fenestra > 照片功能` as a toggle, default-off, and fails closed:
turning it on is rejected and the switch stays off. The stock photo path is
unchanged and no DSP task is submitted.

No Dehaze effect is produced. The C2.01 DSP task 36 slot is the stock
`nopFunction` stub, and no Haze kernel is linked. This slice is the menu,
gating, preimage and diagnostic surface; the pixel path is an open item.

## Why the ZR Haze kernel is not ported

The ZR 2.00 / Zf 3.01 Haze chain runs on the CEVA-XM6 image DSP. Porting it to
C2.01 needs all of the following, none of which is closed:

- CEVA-XM6 relocation. There is no CEVA disassembler, assembler or emulator in
  the project. A byte-level diff of 264 same-name functions between ZR and C2.01
  shows pure link-layout relocation, but the address-load encoding is only
  partially reconstructed and not byte-exact, so moved kernels cannot be
  validated.
- Calibration data. The ZR main-core task-36 builder fills a roughly 16 KiB
  input block from six static coefficient/LUT tables (about 14.5 KiB) and four
  runtime index tables that do not exist in C2.01. Those tables are Nikon
  factory calibration and cannot be derived.
- Parameter semantics. `tagHazeRemovalInputParam` field layout is listed as
  unproven in the private firmware-analysis notes.
- Pipeline insertion point. C2.01 has no main-core caller for task 36; the
  photo-pipeline hook, buffer ownership and cache synchronisation are unknown.

Until each item is closed with instruction-level evidence, shipping a kernel
would be an unverified DSP payload, so the feature stays fail-closed.

## What the switch does

- Catalog: `Z63_EXT_FLAG_DEFAULT_OFF`, `Z63_MENU_AREA_PHOTO`, category
  `Z63_CATEGORY_PHOTO`, no `HIDDEN` flag, so the row is projected on the photo
  category page.
- Arm path: `fx_z63_dehaze_arm()` verifies five pinned C2.01 stock windows
  (`0x40C9076C`, `0x40C90B94`, `0x41878FC4`, `0x41884988`, `0x418F2790`). A
  mismatch returns `FX_INTEGRITY`; a pass returns `FX_CAPABILITY` because no
  provider is linked. Either way the gate rolls the switch back to off.
- A preimage pass only confirms the stock bytes; it does not mean the feature
  works.

## DIAG.TXT fields

`DIAG.TXT` reports `dehaze`, `dehaze_preimage`, `dehaze_provider` and
`dehaze_error`. Expected values on a healthy camera with the switch off:
`dehaze=disabled dehaze_preimage=unknown dehaze_provider=none
dehaze_error=capability`. After an attempted enable: `dehaze_preimage=pass`,
`dehaze_provider=none`, `dehaze_error=capability`. `dehaze_preimage=fail`
means the running firmware does not match the pinned C2.01 windows.

## Evidence still required before a real provider

1. A byte-exact CEVA-XM6 relocation encoder, proven by reproducing the 129
   relocated C2.01/ZR function pairs from the ZR bytes.
2. The task-36 input-block layout and the source of the six coefficient tables
   on C2.01 (or proof that the ZR tables are model-independent).
3. A C2.01 photo-pipeline insertion point with documented buffer lifecycle.
4. Real-camera output comparison: same scene, switch off versus on.
