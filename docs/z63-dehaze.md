# Z6III C2.01 Dehaze: visible switch, no Haze kernel

## Status

`dehaze` is catalog entry 33 (`Z63_FEATURE_DEHAZE`). The arm/select/rollback
state machine and menu cycling live in the M6GA-Plugins `dev-dehaze` WLM; the
Port keeps `dehaze_preimage.c` and the narrow `z63.dehaze` primitives. It is visible in
`Settings > Fenestra > 照片功能` as a default-off switch with 关/低/中/高
strength levels. Route B uses the stock C2.01 Picture Control setter
(`0x05000590`) and performs a readback after every write.

The C2.01 DSP task 36 Haze kernel is not linked. Turning the switch on
requires the five pinned stock windows and the setting preimage to match;
otherwise the arm fails closed and the switch rolls back to off. Enabling a
healthy Route B build sets strength low and reports the stock Picture Control
route; real-camera output comparison remains mandatory before acceptance.

## Checked against the stock program (corrected 2026-12-23): do not wire this route

`0x05000590` is the photo setting **Skin softening**. It is neither Picture
Control (`0x07000f12`) nor Active D-Lighting (`0x07000f14`), as this page said
before. The menu rows `0x2DEA`..`0x2DED` at `0x43EC18C0` carry the stock texts
High / Normal / Low / Off with the help title "Skin softening", and their
handler at `0x40615F54` writes row minus `0x2DEA` to this key. The
stock reader at `0x40606B78` turns the value into text through the byte table
at `0x42BD7C58`: 0 = `HIGH`, 1 = `NORM`, 2 = `LOW`, 3 = `OFF`. The levels
1/2/3 used here for low/medium/high therefore mean normal/low/off, so "high"
switches skin softening off. The camera menu already offers this setting,
and it is not haze removal. The plugin entry stays a placeholder until there is
a real algorithm.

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
- Arm path: the WLM asks `z63.dehaze` to verify the five pinned C2.01 stock
  windows (`0x40C9076C`, `0x40C90B94`, `0x41878FC4`, `0x41884988`,
  `0x418F2790`) and the Picture Control setter preimage through
  `fx_z63_dehaze_preimage_check()` and the Port's `z63.dehaze` setting
  preimage primitive. A mismatch returns `FX_INTEGRITY` or `FX_CAPABILITY`
  and leaves the switch off.
- Strength levels map to stock Picture Control selector values 1/2/3; rollback
  restores the original selector value.
- A preimage pass only confirms the stock bytes; it does not mean real-camera
  visual acceptance has happened.

## DIAG.TXT fields

`DIAG.TXT` reports `dehaze`, `dehaze_preimage`, `dehaze_provider`,
`dehaze_error`, `dehaze_route` and `dehaze_strength`. Expected values on a
healthy camera with the switch off: `dehaze=disabled`,
`dehaze_preimage=unknown`, `dehaze_provider=none`, `dehaze_error=capability`,
`dehaze_route=picture_control`, `dehaze_strength=0`. After a successful Route
B enable: `dehaze=enabled`, `dehaze_preimage=pass`, `dehaze_provider=ready`,
`dehaze_error=0`, `dehaze_route=picture_control`, `dehaze_strength=1`.
`dehaze_preimage=fail` means the running firmware does not match the pinned
C2.01 windows.

## Evidence still required before a real provider

1. A byte-exact CEVA-XM6 relocation encoder, proven by reproducing the 129
   relocated C2.01/ZR function pairs from the ZR bytes.
2. The task-36 input-block layout and the source of the six coefficient tables
   on C2.01 (or proof that the ZR tables are model-independent).
3. A C2.01 photo-pipeline insertion point with documented buffer lifecycle.
4. Real-camera output comparison: same scene, switch off versus low/medium/high.
