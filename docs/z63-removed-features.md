# Features removed before the first release (2026-12-23)

These parts were taken out because their code, tables or resource numbers were
copied from, or could not be told apart from, projects whose licence does not
allow them in a PolyForm Noncommercial tree (RdWing/z63patch, AGPL-3.0-only;
NikonFirmwarePatch, GPL-3.0-only). Anything that comes back has to be written
again from the camera's own behaviour or from public formulas.

| Feature | Catalog id (number kept, not reused) | What the camera does now |
| --- | --- | --- |
| 3:2 (Open Gate) recording | `nraw_opengate` | stock 16:9 |
| ProRes 422 / LT / Proxy | `prores_ctrl` | stock ProRes 422 HQ only |
| H.265 bit rate tiers | `h265_quality` | stock bit rate |
| Anamorphic desqueeze | `desqueeze` | stock picture |
| Black level correction | `black_level` | stock black level (fully removed; see update note below) |
| RAW pre-capture | `raw_precapture` | stock pre-capture (JPEG) |
| N-Log high ISO noise reduction | `item51.nlog_nr` | stock setting |
| View Assist tables for S-Log3 and Log3G10 | part of `item51.view_assist` | see below |
| S-Log3 / Log3G10 live view badge | part of `camera.video.log_display` | original geometric-stroke badges (see update note below) |

A `GATE.CFG` from an older package still loads: the switch bits keep their
positions and the retired ones enable nothing. A plugin of a removed feature
that is still on a card is not started.

## Subsequent compliance cleanup (2026-12-31)

- **Black level (`camera.sensor.black_level`)**: although the legacy
  `src/platform/z63_c201/blacklevel.c` was removed in `945dfb68`, a split
  service copy was later re-introduced in `09a9ab85` under
  `src/platform/z63_c201/module_services/blacklevel*` and
  `port_abi/port_blacklevel.h`. That service, its 11 routes in
  `targets/z63-c201-module-services.json`, its build/link entries, its
  catalog mapping (bit 40 retired and not reused), and its test cases have
  now been completely removed.
- **Log live view badge (`src/platform/z63_c201/module_services/log_png.h`)**:
  the original GPL-3.0-only PNG bytes from `NikonFirmwarePatch` / `z63patch`
  are **not** present in this repository. Commit `97012bc1` redrew all four
  badges from original pure geometric strokes (`tools/make-log-icons.py`), and
  commit `730503a1` restored those original bytes into
  `src/platform/z63_c201/module_services/log_png.h` (`slog3_fill` and
  `log3g10_fill` at 64x32; `slog3_outline` and `log3g10_outline` at 68x36).
  The header notice now documents this provenance explicitly.
- Other rows above reflect the 2026-12-23 baseline; full upstream
  acknowledgements and license boundaries are tracked in
  [CREDITS.md](../CREDITS.md).

## Monitoring S-Log3 and Log3G10

Recording in both curves still works. The camera's View Assist only knows
N-Log, so with View Assist on the preview of an S-Log3 or Log3G10 picture has
the wrong brightness and colour; the recorded file is not affected. Use one of
these instead:

- View Assist off: the flat picture that is recorded;
- a `.cube` made for the curve in `FENESTRA/LUTS/SLOG3` or
  `FENESTRA/LUTS/LOG3G10`, with the LUT route set to `MONITOR`.

A later version can compute the View Assist tables from the published S-Log3
and Log3G10 formulas.
