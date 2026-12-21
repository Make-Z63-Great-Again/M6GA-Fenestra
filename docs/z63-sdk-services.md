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
| `camera.photo.pixel_shift` | 1 | `pixel_shift_merge` | `STATUS`, `CYCLE_SIZE`, `CLEAR`, `TOGGLE(index)` |
| `z63.photo.tools` | 1 | `photo_tools` | `STATUS`, `SELECT_SDR(mode)`, `SELECT_AREA(area)`, `TOGGLE_RAW`, `RESTORE` |
| `camera.photo.enhance` | 1 | `photo_enhance` | `STATUS`, `SELECT_FLICKER(level)`, `SELECT_DARK_CURRENT(level)`, `RESTORE` |

Every request/status structure has a fixed size and contains scalar values or
opaque handles only. No firmware, frame, metadata, buffer or callback address
crosses the EL0 ABI. `camera.photo.pixel_shift` intentionally omits `RUN`;
selection and status stay in the Port without exposing its file sink or merge
runner.

`z63.opengate` is intentionally left unbound in this slice. N-RAW Open Gate
geometry and ProRes Open Gate remain under their separate owner/interface so
this work does not duplicate or partially expose that implementation.
`z63.dehaze` is also deferred until its provider work is scheduled.

Host fixtures cover named lookup, valid calls, wrong version/size/operation
rejection, reserved/range validation and default-off gating. Cross-build
success establishes compilation and linkability only; it is not QEMU or
physical-camera acceptance.
