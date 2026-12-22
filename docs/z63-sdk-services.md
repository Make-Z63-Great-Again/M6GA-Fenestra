# Z6III C2.01 named SDK services

The Z6III C2.01 Port serves these additional named bindings from
`include/fenestra_z63_sdk.h`. They use `FX_BIND_DEVICE` / `FX_CALL_DEVICE`,
reject a wrong version or message size, validate every operation and reserved
field, and remain default-off behind their existing catalog gates and
APP_READY.

| Binding | Version | Gate | Operations |
| --- | ---: | --- | --- |
| `z63.nlog_nr` | 1 | `item51.nlog_nr` | `APPLY(level)`, `RESTORE` |
| `z63.raw.precapture` | 1 | `raw_precapture` | read-only `STATUS` |
| `camera.photo.pixel_shift` | 2 | `pixel_shift_merge` | `STATUS`, `SCAN_BEGIN`, `SCAN_NEXT(max_entries)`, `SCAN_END`, `SELECT(frames)`, `RUN`, `STEP`, `CANCEL` |
| `z63.photo.tools` | 1 | `photo_tools` | `STATUS`, `SELECT_SDR(mode)`, `SELECT_AREA(area)`, `TOGGLE_RAW`, `RESTORE` |
| `camera.photo.enhance` | 1 | `photo_enhance` | `STATUS`, `SELECT_FLICKER(level)`, `SELECT_DARK_CURRENT(level)`, `RESTORE` |
| `z63.opengate` | 1 | `nraw_opengate` | `STATUS(file_type)`, `SELECT(file_type, kind, rate)`, `CLEAR`, `FILE_ALLOWED(file_type, kind, rate)`, `RECORD_HEIGHT(file_type, kind)`, `PRORES_ROW_BPS(file_type, kind, stock_bps)` |
| `camera.video.color` | 2 | `video_color_lut` | `STAGE_CURVE`, `STAGE_VIEW_ASSIST`, `COMMIT`, `RESTORE`, `STATUS` |
| `camera.video.tone` | 1 | `video_color_lut` / `prores_ctrl` / `nraw_tier` | `GET`, `SET`, `CAS(expected_generation)` over the closed tone-key whitelist |
| `camera.video.photo_log` | 1 | `video_color_lut` | `PUBLISH` (474 B cache), `CLEAR` |
| `camera.video.log_display` | 1 | `video_color_lut` | `CONFIG` (48 B), `ASSET` (764 B, four PNG slots), `COMMIT`, `CLEAR`, `STATUS` |
| `camera.card.config` | 1 | `video_color_lut` | `READ` / `WRITE` of one 248-byte record: path 1 `A:\FENESTRA\LUT.CFG`, path 2 the calling module's own `A:\FENESTRA\P_<ID>.CFG` |
| `camera.power.status` | 1 | master switch only | `READ` (percentage, supply, held or not), `FLOOR(percent)`: below it the Port refuses new files outside `FENESTRA` that Fenestra or a module would write; `include/port_power_status.h` |
| `camera.display.scene` | 1 | `compose` | `QUERY`, `SUBMIT` (global page, transparent clear, solid rectangles), `HIDE`, `STATUS`, `VIEW` (`include/port_scene_view.h`) |

`camera.display.scene` draws into the camera's own OSD layer (1024x682) after
the camera has drawn it; there is no second plane. It paints only pixels that
the camera left empty, so icons stay on top, and it remembers per buffer what
it painted and clears exactly that. At most 32 commands and 32768 pixels in a
scene. `GLYPH`, `IMAGE`, `TEXT`, an opaque clear, any other page, `CAPACITY`
and `SET_ZORDER` answer `FX_CAPABILITY`. A scene belongs to the picture area at
the time of `SUBMIT` (`FX_STATE` without live view); when `VIEW` reports another
area the module submits again. Lines are hidden in menus, the i menu, the
information screen and playback. The common part is
`src/services/display_scene.c`; the addresses, the layer checks and the branch
at the layer switch are in `src/platform/z63_c201/module_services/display_scene.*`.

Every request/status structure has a fixed size and contains scalar values or
opaque handles only. No firmware, frame, metadata, buffer or callback address
crosses the EL0 ABI. The `pixel_shift` WLM owns group size, selection mask,
policy and menu state. The Port v2 binding keeps only a privileged scan cursor,
the selected `A:\DCIM` scan indices, and one bounded runner step per `STEP`
call. Completion is reported by a monotonic `completion_sequence`; the runner
hook and card write stubs remain on the Port side.

`z63.opengate` carries numbers only: a movie file-type code (N-RAW 6, ProRes
422 4, ProRes RAW 5, H.265 8-bit 2, H.265 10-bit 3), a plan kind
(`FX_Z63_OG_KIND_OFF/H265/4K/6K`) and a rate code (`FX_Z63_OG_RATE_30/25/24`).
The stock rate row and the MOV sample description stay behind the Port's own
routes; a plugin never receives an address, and bitrates travel as a
little-endian `(low, high)` `uint32` pair. Every request is a fixed 16-byte
all-`uint32` layout. The binding answers `FX_CAPABILITY` while the
`nraw_opengate` switch is off (the catalog default) or the item51 master
switch is off, and `FX_BUSY` for `SELECT`/`CLEAR` while recording. ProRes RAW
6K 30p and every 50p/60p rate stay closed (`FX_CAPABILITY`).
`RECORD_HEIGHT` and `PRORES_ROW_BPS` scale from the stock 16:9 row of the
same plan (ProRes 422 6K 3024→3584, 4K 2160→2560; ProRes RAW 6K 3410→4040,
4K 2276→2692) and leave any other pair unchanged.

`z63.dehaze` is deferred by owner priority: there is no `z63.dehaze` binding
and no `z63_svc_dehaze*` provider in this tree. The `dehaze` catalog switch
(`z63.c201.dehaze`) stays default-off and fail-closed.

Host fixtures cover named lookup, valid calls, wrong version/size/operation
rejection, reserved/range validation and default-off gating. Cross-build
success establishes compilation and linkability only; it is not QEMU or
physical-camera acceptance.

`camera.video.color` v2 is the C1 transaction shell: one owner stages a
229-point Log curve and/or a 280-byte View Assist record, then `COMMIT`
applies the ten Log slots, the tone-2 carrier and the View Assist record
under one rollback snapshot. Tone 3 is refused; `RESTORE`, module `DETACH`
and `PANIC` restore the pre-commit caves, ten slot words, tone and published
View Assist slot. The old `z63.log_curve`, `z63.view_assist` and `z63.tone`
bindings remain as compatibility aliases; `z63.tone` shares the Port-owned
per-key generation with `camera.video.tone`. This first step only adds the
ABI, transaction shell and double-buffered RW caches; the legacy Log display,
photo Log and View Assist hot hooks keep consuming the existing Port policy
until the hot-path migration step switches them to the published caches.
