# Z6III C2.01 Item 51: native video menu slice

Status: C2.01 Port compiles and host tests pass; no QEMU, real camera,
recording, playback, or NLE validation has been run.
Removed parts: [z63-removed-features.md](z63-removed-features.md).
Log 类型 × View Assist 的互锁与图标门控见
[z63-log-view-assist.md](z63-log-view-assist.md)。

The C2-4 pixel-shift group-browser and FNX1 merge foundation is documented in
`docs/z63-item51-pixel-shift.md`.

## Master switch and native placement

`设定 > 扩展功能` keeps diagnostics plus one `Features: Off/On` row.  The
master switch defaults **Off**.  While Off, the video page and all
feature menu entries resolve to stock and every route passes the stock call
through unchanged.

While On:

- `Video recording > N-RAW quality` offers High / Fine / Normal / Basic.
- `Video recording > Log type` offers
  N-Log / S-Log3 / Log3G10.
- The stock `View Assist` row (page `0x193`, row 88, item `0x33d1`) opens
  an Off / On page (`0x700B`).

The rows are inserted into a copy of the stock page
`group=2, page=0x10A` (`0xA02908F10`, descriptor `0xA028CAE10`).  The stock
45-row table is retained; row 9 and the inserted rows carry N-RAW quality
and Log type.  Page `0x193` keeps
the stock rows and event table until the View Assist feature is armed; only
row 88's enter handlers are replaced.  The features have independent
`extension_gate` catalog entries (`item51.log_type`,
`item51.view_assist`) and item-state bits; the master Off path returns the
original page/descriptor/event tables and clears those bits and values.
Menu selection and the master switch are refused while a recording session
is busy.

## Feature behavior

- N-RAW maps the native-menu tiers to absolute budget factor indices
  `{Basic 0, Fine 1, Normal 7, High 2}`.
  The lease-based N-RAW mapping now arrives through
  `camera.video.codec_nraw` v2 from the `nraw_tier` WLM; the Port hook keeps
  only the mechanical apply.
- Log type writes the generalized H.265 Log cave and View Assist writes `0x06001862`.

## C5 single-point AF subject overlay

The C5 feature is registered as `af_subject_overlay` in the shared extension
gate.  While the master switch and the feature are enabled, a copy of the
stock photo subject-detection page (`group=2, page=0x92`, object
`0xA02906210`, descriptor `0xA028DA590`) keeps its seven original rows and
callbacks and appends row `0x7f88` (`单点 AF 主体叠加`).  That row opens
`0x7011` with Off / On / Back; both choices stay on the subpage so the current
selection is visible.  With the master switch Off, the native page lookup
returns the unmodified stock page and `0x7011` is hidden.

Disassembly of the stock C2.01 image established the settings and gates:
focus mode is `0x0600056C` (1 AF-S, 2 AF-C), AF-area mode is `0x0600056D`
(1 single-point, row `0x2CD2` control `0xBF7`), and subject category is
`0x0600058D` (0 Off, 1 Auto, 2 People, 3 Animal, 4 Vehicle, 5 Birds,
6 Airplanes).  Photo and video state gates `0x4047C9DC` / `0x404B0A14`
require focus mode 1 or 2 and call the shared state builder `0x40509BDC`.
The Port wraps the two call sites (`0x4047CA6C` / `0x404B0A9C`), keeps the
stock result untouched, records the AF-area and subject values through the
stock setting getter, and refreshes the fail-closed `afcg` gate.

The reused pure C99 `af_codec_gate_core` admits the overlay only for
`AF_SINGLE_POINT` with an exact codec/readout/geometry/fps/bit-depth profile,
temperature and per-rail budgets, fresh matching telemetry, and explicit
overlay capability.  The current C2.01 Port has no validated CEVA-to-OSD
telemetry provider, so the hook always supplies no telemetry and clears any
active plan instead of drawing a synthetic or fixed box.  Single-point AF
focus ownership, lens commands, and stock OSD output remain unchanged until
remains unchanged; the menu switch does not claim hardware acceptance.

## Photo Tools Slice

`host/z63_item51_preimages.py` pins the C2.01 photo-tools windows and instruction sites (`photo.*`).

`host/build_z63_card_port.py` validates the image, windows, site words,
targets, menu descriptor, N-RAW row/event table and factor table before
emitting `fx_z63_item51_preimages`.  The generated table is hashed by
`fx_card_port_preimage_check()` before `fx_card_port_install()` enters its
commit phase; any mismatch returns `FX_INTEGRITY` and no route word is
written.  Each route additionally retains the existing pre-write word check
and rollback path.  The C2.01 loader also enforces the image SHA-256.

Run:

```powershell
$env:FENESTRA_Z63_ORIGINAL = '<local-root>\<stock-image.bin>'
python tests/verify_item51_preimages.py --original $env:FENESTRA_Z63_ORIGINAL `
  --json build/item51-preimages.json
python -B -m unittest tests.test_z63_item51 `
  tests.test_z63_fenestra_gate tests.test_z63_services -v
```

## Still open

- No cold-boot persistence for the Extensions master or native menu selections;
  they reset to the stock-safe defaults on reboot.
- No real N-RAW encoder/NLE check.  The native menu rows are visible regardless of the
  current movie file type.
- QEMU interaction and all physical-camera checks remain pending.
- The photo-tools menu slice (`docs/z63-item51-photo-tools.md`) covers SDR
  HEIF/JPEG choice, the three still crop rows and RAW uncropped state; stock
  sensor geometry, HEIF encoder routing and full-FX NEF/XMP behavior remain
  pending and must not be treated as implemented.
