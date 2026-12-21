# Z6III C2.01 SDR HEIF camera bring-up

This document records the physical-camera acceptance path for the SDR-J and
SDR HEIF route. Host fixture and QEMU cold-boot evidence exist for the current
source. Physical-camera acceptance remains pending and must follow the
checklist in `z63-item51-sdr-heif-realcam.md`.

## Hooks installed

- `0x41051CDC` (`BL 0x410520B0`, stock word `0x940000F5`) is replaced with a
  Port wrapper. The wrapper preserves the stock context-copy arguments,
  calls `fx_z63_photo_tools_sdr_apply_ctx(ctx=x19)` and then continues the
  original context-copy call.
- The helper reads `ctx+0x294` (combo) and `ctx+0x2FC` (mode). When the
  master switch, `photo_tools`, wired flag, stock instruction preimages,
  ordinary still mode, SDR tone (`0x07000593 == 0`), stock crop and
  `sdr_heif` state all pass, it maps only stock JPEG mode `0` (combo `0` or
  `3`) to HEIF mode `1` at `ctx+0x2FC`.
- The context-copy wrapper does not write tone. The SDR-J menu entry commits
  `0x07000593 = 0` through `fx_z63_photo_tools_select_sdr` before opening the
  SDR format page, so the stock HEIF path is selected without switching to HLG.
- Downstream stock reads remain untouched and preimage-gated: descriptor
  `0x41040380/0x410403B4/0x410403BC`, admission and capacity reads,
  DCF plan `0x40E818F8/0x40E818FC/0x40E81900`, naming
  `0x408BC518/0x408BC558/0x442763D0`, container dispatch `0x40E91E44`,
  encode job `0x40E94108/0x40E9410C/0x40E94110`, worker/encoder submit, and
  BMFF writer `0x406F77E0/0x406F7804`.
- `fx_z63_photo_tools_sdr_heif_wired()` is `1` on AArch64. Any mismatched
  route word or pinned instruction still closes the route/menu and returns
  the stock mode, which is stock JPEG when the gate fails.

## Menu entry and camera test

1. Enable the Extensions master switch and the `photo_tools` feature.
2. Open photo shooting > tone mode (page 45). The SDR row is labelled
   `SDR-H` or `SDR-J`; open it to reach the SDR format child page `0x700D`.
3. Choose `HEIF`; the child page marks `✓ HEIF` and the tone row shows
   `SDR-H`. Return and shoot an ordinary still.
4. Check the card: expect a `.HIF` file, HEIF DCF type, 10-bit SDR output
   (not HLG). Re-open the menu, choose `JPEG`, and confirm the next still is
   stock `.JPG`.
5. Also test the stock JPEG+RAW combo if available; the intended override
   applies to stock combo `0` or `3` only. HLG and RAW modes must remain
   stock.

## Still unproven on hardware

- Whether job-param `+0x18` is initialized to `1` on the HEIF path and is
  sufficient for the encoder descriptor (the stock initializer is pinned
  but not proven equal to `ctx+0x2FC`).
- Whether the encoder and BMFF writer accept the forced SDR+HEIF state and
  emit valid 10-bit SDR pixels, correct colour tags and DCF `.HIF` naming.
- Whether any capture path reads the snapshot mode before `0x41051CDC` or
  otherwise bypasses the context-copy hook.

## Likely failure signs and recovery

- No SDR menu/row or selecting HEIF immediately bounces: the gate or
  preimage failed; choose JPEG or disable `photo_tools`/the Extensions master
  switch. If the Port fails installation, the camera stays on stock routes.
- A `.HIF` is missing or has a `.JPG` name: the hook did not run or DCF/naming
  rejected the state; switch the menu back to JPEG and replace the Port with
  the previous known-good `P_236BBD.BIN` backup.
- Black frame, encode failure, camera freeze or shutdown: turn the power off,
  remove the modified card, and boot with the previous card backup or the
  stock `P_236BBD.BIN` (or remove `A:\FENESTRA\PORTS\P_236BBD.BIN`). Do not
  write Flash/NVM while recovering; use the camera's normal menu to set
  Tone mode back to SDR/JPEG on stock firmware.
