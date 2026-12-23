# Item 51 photo tools: SDR HEIF, still crops, RAW uncropped

Status: host-tested menu/state slice plus gated RAW-uncropped NEF metadata
hooks and pure wide-crop geometry.  No physical-camera, encoder, live-view,
AF/touch, playback or external-viewer validation has been run.

## Native placement and gating

The feature is registered in `extension_gate` as `photo_tools` (provider
`camera.photo.tools`, no Setup row).  Both the Extensions master switch and the
gate must allow it; otherwise `fx_z63_menu_page()` returns the unmodified group
2 pages 43 / 44 / 45 and hides page `0x7007`.

When active:

- Photo shooting > Tone mode (page 45) labels the SDR row `SDR-J` or `SDR-H`
  and opens an Extensions child page `0x7007` with JPEG / HEIF choices.  Choosing
  either writes stock tone key `0x07000593 = 0` (SDR) and records the HEIF
  preference in Port state.
- Photo shooting > Image area (page 43) gains a `RAW 不裁切` / `關閉·開啟`
  toggle row backed by Port state.  No stock setting is changed by that toggle.
- Choose image area (page 44) keeps the stock five-row page unchanged and
  never writes the non-stock values `2`, `3`, or `6` to `0x07000501`.  Those
  retired values return `FX_CAPABILITY`; only stock areas `0, 1, 4, 8` are
  writable.  Persisted non-stock values are normalized back to the last stock
  area (FX by default) on arm, page sync, and rollback.

All selections are refused while recording, when the feature gate is off, or
when the runtime preimage words fail.  In high-speed release modes (stock key
`0x2026 > 2`) retired crops, HEIF and RAW uncropped are refused while the
stock FX/DX/1:1/16:9 rows and SDR/JPEG choice keep their stock behavior.
A failed write/read-back restores the previous image-area value.  Turning the
master switch off runs the feature rollback: it restores the last stock image
area (FX if unknown), clears `sdr_heif` and `raw_uncropped`, and returns every
photo page to the stock implementation.

## RAW uncropped and wide-crop boundary

- `photo_raw.c` reports a full-FX `6048x4032` NEF frame while the compressed
  image keeps the selected stock crop when the gate, ordinary photo mode and
  `raw_uncropped` toggle allow it.  The same state refuses recording and
  high-speed release modes and otherwise returns identical NEF/compressed
  rectangles.
- `photo_nef_writer.c` wraps the three stock NEF metadata writers
  (`0x4071d868` MakerNote 0x0045, `0x4071b0c0` NEFInfo 0x000B with
  CRC-16/CCITT-FALSE, `0x40718c3c` embedded XMP).  Each wrapper calls the
  stock writer through its displaced-instruction stub first and only patches
  the emitted record when RAW uncropped is admitted.  Stock-only crops never
  produce a `crs:Crop*` XMP packet, so the XMP writer sidecar path stays
  fail-closed until a custom crop can be selected.
- `photo_crop.c` and `xmp_meta_core.c` are pure host-tested geometry and XMP
  helpers ported from the earlier wide-crop package.  They compute the
  planned 4:3 (`5376x4032`), 2.39:1 (`6048x2528`), 65:24 (`6048x2232`) and
  stock rectangles, but retired ImageFrame values `2/3/6` remain rejected.
  The legacy still-size-query and photo AF/touch mapping routes are not
  installed because they would only serve those retired values; route B true
  crop remains fail-closed.
- Provenance: adapted from `J-X-C-Z` internal wide-crop package
  (`bluegill` commit `27c5691`, integrated as `570e04b`, author `J-X-C-Z`)
  onto baseline `cc35389`; project license PolyForm-Noncommercial-1.0.0 as recorded in
  `PUBLICATION.json`, with no third-party code added.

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
  geometry for 4:3, 2.39:1 and 65:24 has not been wired.  The three values
  remain fail-closed and are never written to the stock setting; route B
  true crop lands separately.  In the v3c card build
  (`FX_Z63_ROUTE_B_PRODUCTION=1`, see `docs/z63-routeb-production.md`) the
  image-area page adds private 2.39:1 / 65:24 rows without writing the stock
  setting; host fixtures keep the macro off unless explicitly built for it.
- SDR HEIF is a format preference in Port state; the HEIF encoder/file-route
  and its metadata ordering/colour tags are not changed here.
- RAW uncropped changes only the host-tested NEF frame/metadata hooks for
  stock crops; physical NEF payload size, XMP sidecars for custom crops and
  NX Studio/external-viewer output remain unverified.
- The i-menu picker and Fn image-area strip are separate stock pages and are
  not projected in this slice.

## SDR HEIF route and encode-chain gate slice (2026-12-19)

Source: unmodified Nikon Z6III C2.01 `<stock-image.bin>` (SHA-256
`<stock-image-sha256>`).
The WIP route installs one stock call-site hook at `0x41051CDC` (the BL
immediately after `snapshot+0x3E0 -> ctx+0x2FC`). The AArch64 wired flag is
`1`; any route or stock-word preimage mismatch still disables the menu,
selection and mode override and falls back to stock JPEG.

- `fx_z63_photo_tools_sdr_preimage_ok()` pins the eight route windows and ten
  encode-chain windows in `host/z63_item51_preimages.py`; on AArch64 it checks
  the exact stock instruction words, and any mismatch closes the menu, route
  and selection.
- `fx_z63_photo_tools_sdr_route_ready()` is the single gate: feature master
  and `photo_tools` gate, wired flag, SDR preimages, ordinary still release,
  not recording, tone readback `0` (SDR), stock image area, RAW uncropped off,
  and `sdr_heif` selected.
- `fx_z63_photo_tools_sdr_effective_mode(port, stock_mode, combo)` maps only
  stock JPEG `0` to HEIF `1` when the gate is ready and combo is `0` or `3`;
  stock HLG/HEIF (`1`), RAW (`2`), other combos and any failed gate return the
  stock mode unchanged.
- `fx_z63_photo_tools_sdr_chain_mode(port, stock_mode, combo, dcf_type,
  container_job)` adds the next fail-closed consistency check: an SDR HEIF
  override is returned only when DCF type is HEIF (`1`) and container job is
  HEIF (`3`); any mismatch falls back to the stock mode. Stock HLG/RAW
  pass-through is unchanged.

The installed wrapper preserves the stock `x0/x1` arguments, calls
`fx_z63_photo_tools_sdr_apply_ctx(ctx=x19)` and then executes the original
`0x410520B0` context-copy call. For SDR+JPEG (stock mode `0`, combo `0` or
`3`) it stores mode `1` into `ctx+0x2FC`; the stock SDR tone key
`0x07000593` remains `0`, so the downstream pipeline follows stock HEIF
format/DCF/naming/container/encoder branches without selecting HLG.

Menu wiring is restored in the same slice: photo shooting > tone mode
(page 45) shows `SDR-J`/`SDR-H` on the SDR row and opens page `0x700D` with
`JPEG` and `HEIF` choices. The page and row are hidden unless the master
switch, `photo_tools`, wired flag and stock instruction preimages all pass.

Encoding-chain call sites verified statically from the same image (not
executed on hardware in this slice): ctx+`0x2FC` mode read and `mode == 1`
branch at `0x40E94108`/`0x40E9410C`/`0x40E94110`; encode job call
`0x40E941DC -> 0x40E5FAE4`; serialized worker `0x40E5FB20 -> 0x40C9662C`;
worker step calls `0x40C96764`/`0x40C96868 -> 0x40C96DAC`; config/descriptor
preparation `0x40C96DF8 -> 0x40C98378` and `0x40C96E04 -> 0x40C98564`; a
job-param `+0x18 == 1` flag (initialized to 1 by the job block; not yet
proven to equal `ctx+0x2FC`) copied to encoder descriptor byte 0 at
`0x40C96E44`/`0x40C96E4C`/`0x40C96E5C`; descriptor validation
`0x40C96E64 -> 0x40C5B220`; submit at `0x40C96EB4 -> 0x40C5B238`; dispatch
`0x40C41C58`/`0x40C41C5C`/`0x40C41C60`/`0x40C41C78 -> 0x40C537D0`; register
submit/wait `0x40C53848`/`0x40C5385C`/`0x40C538CC`/`0x40C5391C` and encoded
length store `0x40C539B0`; stream copy `0x40E5FF04 -> 0x40C964D4` and wrapper
`0x40E9421C -> 0x40E5FEF0`; stock BMFF writer `0x406F77E0 -> 0x40CCF56C`,
`0x406F7804 -> 0x40CCF5D8`, and box construction `0x40CCF5C4 -> 0x40CD0CE0`.
Hardware encoder acceptance, request retirement, output pixel validity,
`.HIF` naming and failure rollback still need camera/QEMU acceptance in this
WIP.
