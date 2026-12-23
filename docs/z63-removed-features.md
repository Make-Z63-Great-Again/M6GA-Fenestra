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
| Black level correction | `black_level` | stock black level |
| RAW pre-capture | `raw_precapture` | stock pre-capture (JPEG) |
| N-Log high ISO noise reduction | `item51.nlog_nr` | stock setting |
| View Assist tables for S-Log3 and Log3G10 | part of `item51.view_assist` | see below |
| S-Log3 / Log3G10 live view badge | part of `camera.video.log_display` | stock N-LOG badge |

A `GATE.CFG` from an older package still loads: the switch bits keep their
positions and the retired ones enable nothing. A plugin of a removed feature
that is still on a card is not started.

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
