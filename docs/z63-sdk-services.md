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
