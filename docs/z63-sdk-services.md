# Z6III C2.01 named SDK services

The Z6III C2.01 Port serves these additional named bindings from
`include/fenestra_z63_sdk.h`. They use `FX_BIND_DEVICE` / `FX_CALL_DEVICE`,
reject a wrong version or message size, validate every operation and reserved
field, and remain default-off behind their existing catalog gates and
APP_READY.

| Binding | Version | Gate | Operations |
| --- | ---: | --- | --- |
| `camera.photo.pixel_shift` | 2 | `pixel_shift_merge` | `STATUS`, `SCAN_BEGIN`, `SCAN_NEXT(max_entries)`, `SCAN_END`, `SELECT(frames)`, `RUN`, `STEP`, `CANCEL` |
| `z63.photo.tools` | 1 | `photo_tools` | `STATUS`, `SELECT_SDR(mode)`, `SELECT_AREA(area)`, `TOGGLE_RAW`, `RESTORE` |
| `camera.photo.enhance` | 1 | `photo_enhance` | `STATUS`, `SELECT_FLICKER(level)`, `SELECT_DARK_CURRENT(level)`, `RESTORE` |
| `camera.video.color` | 2 | `video_color_lut` | `STAGE_CURVE`, `STAGE_VIEW_ASSIST`, `COMMIT`, `RESTORE`, `STATUS` |
| `camera.video.tone` | 1 | `video_color_lut` / `nraw_tier` | `GET`, `SET`, `CAS(expected_generation)` over the closed tone-key whitelist |
| `camera.video.photo_log` | 1 | `video_color_lut` | `PUBLISH` (474 B cache), `CLEAR` |
| `camera.video.log_display` | 2 | `video_color_lut` | `CONFIG` (48 B), `COMMIT`, `CLEAR`, `STATUS` |
| `camera.card.config` | 1 | `video_color_lut` | `READ` / `WRITE` of one 248-byte record: path 1 `A:\FENESTRA\LUT.CFG`, path 2 the calling module's own `A:\FENESTRA\P_<ID>.CFG` |
| `camera.power.status` | 1 | master switch only | `READ` (percentage, supply, held or not), `FLOOR(percent)`: below it the Port refuses new files outside `FENESTRA` that Fenestra or a module would write; `include/port_power_status.h` |
| `camera.af.subjects` | 1 | master switch only | `LOOK` (subjects with their parts), `AREA` (brightness of a rectangle of the tracking image), `ENTRY`; read only, `include/port_subjects.h` |
| `camera.af.prefer` | 1 | master switch only | `STATUS`, `SET(id, birth, lease)`, `CLEAR`; `include/port_subject_prefer.h` |
| `camera.display.scene` | 1 | `compose` | `QUERY`, `SUBMIT` (global page, transparent clear, solid rectangles), `HIDE`, `STATUS`, `VIEW` (`include/port_scene_view.h`) |

`camera.display.scene` draws into the camera's own OSD layer (1024x682) after
the camera has drawn it; there is no second plane. It paints only pixels that
the camera left empty, so icons stay on top, and it remembers per buffer what
it painted and clears exactly that. At most 32 commands and 32768 pixels in a
scene. `GLYPH`, `IMAGE`, `TEXT`, an opaque clear, any other page, `CAPACITY`
and `SET_ZORDER` answer `FX_CAPABILITY`. A scene belongs to the picture area at
the time of `SUBMIT` (`FX_STATE` without live view); when `VIEW` reports another
area the module submits again. On C2.01 the successful `VIEW` reply also sets
`value[0]` to 1 when the stock framing grid is visible on the active LCD or EVF.
It is zero otherwise, including on older Ports. The `FxSceneView` size and flags
are unchanged. Menus and playback own the OSD until live view returns, so any
pending erasure waits for the next live buffer. The common part is
`src/services/display_scene.c`; the addresses, the layer checks and the branch
at the layer switch are in `src/platform/z63_c201/module_services/display_scene.*`.

Every request/status structure has a fixed size and contains scalar values or
opaque handles only. No firmware, frame, metadata, buffer or callback address
crosses the EL0 ABI. The `pixel_shift` WLM owns group size, selection mask,
policy and menu state. The Port v2 binding keeps only a privileged scan cursor,
the selected `A:\DCIM` scan indices, and one bounded runner step per `STEP`
call. Completion is reported by a monotonic `completion_sequence`; the runner
hook and card write stubs remain on the Port side.

## `card.files` on this Port

`QUERY` tells which operations there are: OPEN, OPEN_EXT, READ, WRITE, SEEK,
CLOSE, RENAME, READ_MODULE, WRITE_MODULE and the three DIRECTORY operations.
There is no delete and no folder creation. Writing has these limits:

- Only `A:\FENESTRA\<name>` or `A:\FENESTRA\<folder>\<name>`; the folder must
  exist. Slot 2 (`B:`) cannot be opened, and photos cannot be written.
- Not the folders PORTS, PLUGINS, FONTS, MODELS and NVM, not `*.BIN` and
  `*.WLM`, not `S_*`, `B_*`, `P_*` in `FENESTRA`, and not the files the Port
  keeps itself (GATE.CFG, LUT.CFG, its logs). `FX_CAPABILITY`.
- Open modes CREATE_EXCLUSIVE and WRITE_TRUNCATE. The second removes the old
  file and makes a new one, because new data written over an existing file was
  lost at power-off on this camera. READ_WRITE and ORIGINAL_FLAGS are refused
  for the same reason. A file that must survive a failed write needs another
  name first; RENAME does not replace an existing file.
- `FX_INTERRUPTED` before APP_READY. `FX_BUSY` while a movie is recorded:
  nothing was done, repeat the request later. CLOSE always works.

`z63.file` is the same service without writing and OPEN_EXT.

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
