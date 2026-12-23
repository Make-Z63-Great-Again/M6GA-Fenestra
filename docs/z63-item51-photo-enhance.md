# Item 51 photo enhancement: exposure smoothing and long-exposure dark-current threshold

Status: C2.01 Port host coverage and AArch64 compilation are verified; no QEMU
or physical-camera acceptance has been run. Pixel output is expected to remain
unchanged by this slice.

## Source and license

Adapted from the J-X-C-Z Round 5 photo_enhance chain on
`J-X-C-Z/ds-photoenh-r5` (`e973747`, `7ae22a6`, `c3e07db`, `ad5428c`,
`49cb039`), rebased onto the integrated C2.01 baseline `cc35389`. Upstream
author: J-X-C-Z. License: PolyForm Noncommercial 1.0.0 with the project photography
permission in `EXCEPTIONS.md` (see `LICENSE`/`NOTICE`).

## Catalog, flags and native placement

`photo_enhance` is extension_gate ID 26 at catalog index/bit 26. Slot 25 is
reserved for the unified `item51.custom_lut` (ID 27) entry as a hidden,
default-off placeholder so later LUT integration keeps the Round 5 bit layout
instead of shifting photo_enhance onto bit 25. Both new slots are clear after
factory restore and fresh registration. Legacy FXGT1 records keep the original
25 bits (`0x01ffffff`); bits 25 and 26 stay clear.

The implemented photo_enhance entry carries `Z63_EXT_FLAG_DEFAULT_OFF` and is
not marked `Z63_EXT_FLAG_HIDDEN`: `HIDDEN` permanently rejects gate
authorization and enabling (`z63_extension_gate.c`), while this feature is
designed to stay hidden and inert until the Extensions master switch and the
individual photo_enhance switch are both On. `设定 > 扩展功能 > 照片功能`
projects the individual switch; the native rows stay off the photo page until
then.

When enabled, `照片拍摄` (group 2, page `0x1B`) gains two rows before the
verified 48-row stock table:

- `延时曝光平滑`: Off / Low / High (text ID `3508`, row ID `0x7f48`).
- `长曝暗电流门限`: Stock / Extended (text ID `3509`, row ID `0x7f49`).

These IDs avoid the C4 WAV option rows `0x7f60..0x7f65` and their cached
confirmation events, and avoid the C4 text range `3474..3479` plus the Round 5
LUT text range `3482..3507`. Confirmation callbacks also check that the page
context descriptor still matches the projected photo-enhancement page.
Turning the feature or master switch Off restores the stock page.

## Runtime model

- Exposure smoothing intercepts the verified C2.01 common DSID setter tail
  (`0x403ffcd4 -> 0x410df3d0`) for `ShutterSpeed=0x07000208`,
  `IsoSense=0x07000f08` and `FNumber=0x07000f09`, limiting writes to
  1/6 EV (High) or 1/3 EV (Low) over six writes. All other keys and the
  disabled path pass the original arguments to stock unchanged.
- The interval-duration CBZ at `0x406294a8` is reproduced when disabled. With
  Extended selected and stock LENR Off, the bounded dark-current model
  (temperature/exposure based, capped at 1023 DN) admits LENR at the 192 DN
  policy floor. Stock LENR On remains unchanged.
- Selections fail closed during recording, in high-speed release modes, on a
  failed stock preimage, or when either gate refuses the feature. Stock writes
  are read back; rollback restores captured stock values and resets state.

## Card persistence

Both choices persist in a 16-byte `A:\FENESTRA\PHOTOENH.CFG` record: magic
`FXPH1\0\0\0`, smoothing level, dark-current level, two zero bytes, and CRC32
over the first 12 bytes. Writes use overwrite flags `0x301u` so an existing
valid record is sealed again. The legacy long name `PHOTO_ENH.CFG` is ignored
(fail-closed). Missing, truncated, wrong-magic/CRC, reserved-nonzero or
out-of-range records leave stock Off/Stock unchanged; the next menu selection
rewrites a valid record. The file is not deleted on rollback.

`tools/photo_enh_cfg.py` and `tests/test_photo_enh_cfg.py` provide an offline
generator/checker/corruption-recovery tool operating only on explicit host
files.

## Verification

- Host targeted tests: `tests/test_fenestra_gate.py`,
  `tests/test_z63_photo_enhance.py`, `tests/test_photo_enh_cfg.py`,
  `tests/test_z63_fenestra_gate.py` and the full host suite.
- Preimages: `tests/verify_item51_preimages.py` against the pinned C2.01
  `<stock-image.bin>` (photo page 27, interval timer and LENR/route windows).
- AArch64: `card-core` and `card-port --target z63-c201` via `fenestra.py`.

## Still open

- No QEMU run (skipped by integration-owner instruction), no physical-camera
  menu interaction, no real exposure stepping / LENR image or RAW parity
  check, and no power-loss card persistence check.
- The 192 DN extended admission floor is a Port policy, not a confirmed Nikon
  threshold table.
