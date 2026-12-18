# Item 51 photo tools: SDR HEIF, still crops, RAW uncropped

Status: host-tested menu/state slice.  No QEMU, physical-camera, encoder,
live-view, AF/touch, playback, NEF/XMP or external-viewer validation has been
run.

## Native placement and gating

The feature is registered in `extension_gate` as `photo_tools` (provider
`camera.photo.tools`, no Setup row).  Both the Fenestra master switch and the
gate must allow it; otherwise `fx_z63_menu_page()` returns the unmodified group
2 pages 43 / 44 / 45 and hides page `0x7007`.

When active:

- Photo shooting > Tone mode (page 45) labels the SDR row `SDR-J` or `SDR-H`
  and opens a Fenestra child page `0x7007` with JPEG / HEIF choices.  Choosing
  either writes stock tone key `0x07000593 = 0` (SDR) and records the HEIF
  preference in Port state.
- Photo shooting > Image area (page 43) gains a `RAW 不裁切` / `關閉·開啟`
  toggle row backed by Port state.  No stock setting is changed by that toggle.
- Choose image area (page 44) has seven rows in this order:
  FX, DX, 4:3, 1:1, 16:9, 2.39:1, 65:24 (XPan).  Row 2 replaces the stock
  disabled 5:4 placeholder.  Selections write and read back stock key
  `0x07000501` with values `0, 1, 2, 8, 4, 3, 6`.  The page-enter callback
  highlights the row matching the read-back value, including the three added
  values.

All selections are refused while recording, when the feature gate is off, or
when the runtime preimage words fail.  In high-speed release modes (stock key
`0x2026 > 2`) the three added crops, HEIF and RAW uncropped are refused while
the stock FX/DX/1:1/16:9 rows and SDR/JPEG choice keep their stock behavior.
A failed write/read-back restores the previous image-area value.  Turning the
master switch off runs the feature rollback: it restores the last stock image
area (FX if unknown), clears `sdr_heif` and `raw_uncropped`, and returns every
photo page to the stock implementation.

## Preimages

Every page, descriptor, callback table, row/event table, handler table and
native helper used by this slice is pinned in `host/z63_item51_preimages.py`.
The three page templates at `0x452f*` are outside stage-6's mapped image and
are host-verified + deferred (`flags = 0x3`); mapped descriptors, tables and
code are hashed before Port install.  Because later routes patch some pinned
windows, runtime checks validate only the exact unmodified setting/UI entry
words; the full SHA-256 table remains the install-time commit gate.  The test
disassembly also verifies the stock image-area and tone callbacks write the
expected keys/values.

## Still open

- The C2.01 sensor-window, JPEG/HEIF size, crop-edge, preview, AF and touch
  geometry for the three added area values has not been hooked.  This slice
  writes the selected value to the stock setting and exposes it through Port
  state; stock geometry and downstream pixel behavior must be verified and
  handled by a later capture-pipeline change.  Do not deploy the three added
  crop values to a physical camera until that pipeline lands, and return to
  FX before flashing any other firmware.
- SDR HEIF is a format preference in Port state; the HEIF encoder/file-route
  and its metadata ordering/colour tags are not changed here.
- RAW uncropped is a Port-state toggle only; full-FX NEF storage and XMP crop
  metadata are not changed here.
- The i-menu picker and Fn image-area strip are separate stock pages and are
  not projected in this slice.
