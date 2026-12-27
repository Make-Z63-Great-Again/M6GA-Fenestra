# Z6III C2.01 Log3G10 and S-Log3 port

## Result

The Z6III C2.01 port now has one gated Log injection path for N-Log, S-Log3,
and Log3G10. Both custom Logs select tone 2 (the stock N-Log carrier) at
0x06000F3E and at the ProRes tone key: C2.01 only accepts tone 1 and 2 in the
H.265 branch, and any other value falls to the AUTO template and records SDR.
The custom curve is installed by the curve producer and its two callers, not
through the tone key. Each successful tone write is read back before the new
Log state is accepted.

The S-Log3 row is generated from Sony's published S-Log3 OETF and sampled at
229 points into the positive Q15 table used by the C2.01 Log slots. The table
uses the continuous low branch and the 0.19 high-branch reference constant.

The .cube path is a software implementation. Z6III C2.01 has no native
NlogLut product chain in DSP tasks 37 and 38, so this port parses the cube on
the card, samples it in the host-side runtime, and projects a neutral-axis
229-point curve into the existing Log slot chain for record output. A LUT
on a monitor route replaces the View Assist matrix and 33/31-point curves for
the preview. Without a LUT the camera's own N-Log tables stay in use, so View
Assist does not match S-Log3 or Log3G10; see
[z63-removed-features.md](z63-removed-features.md).

The feature remains behind the existing extension gate. No Flash, NVM, or
physical card write is part of this port or its validation.

## Root causes fixed

The earlier implementation had four independent blockers.

1. The H.265 tone dispatch stopped at SDR, HLG, and N-Log. Log3G10 never
   reached an effective branch.
2. The AArch64 CSEL emitter used the W-register encoding while the Log
   template pointer is 64-bit. The new X-register encoding emits 0x9A890179.
3. LUT refresh always installed its curve through the S-Log3 cave. Log3G10
   therefore selected the wrong curve storage.
4. LUT monitor preview reused the explicit View Assist save slot. A route
   change could overwrite the user's setting, and an early APP_READY return
   could skip configuration restoration.

The runtime now keeps separate LUT-owned View Assist state, restores the
explicit setting on LUT exit, retries configuration after APP_READY, and rolls
back the Log cave, selection, and tone when a write or readback fails.

## ZR 2.00 to Z6III C2.01 mapping

The table records the porting boundary found in the private firmware analysis.
Only the public document names are referenced here.

| ZR 2.00 implementation | Z6III C2.01 state | Port used here |
|---|---|---|
| RWGLOG3G10 template at 0x44438710, enum 0x8003, and Picture Control 502 | No RWG template, 502 mapping, or Log3G10 label | Clone the N-Log template at 0x441D4464 in software, assign enum 0x8003, and install the private name and curve |
| 0x4131DCD0 generates 229 points and copies six output slots at +0xBE6, +0xDB0, +0xF7A, +0x1144, +0x130E, and +0x14D8 | 0x41127250 writes fixed curves into the same six-slot shape | Generate separate S-Log3 and Log3G10 rows and project each through the C2.01 six-slot injection chain |
| DSP tasks 37 and 38 consume NlogLut | Tasks 36 through 63 are empty for this product path and tasks 37 and 38 are nopFunction | Keep cube parsing and sampling in the software runtime, then use View Assist and the Log slot curve projection |
| LUT import at 0x4129F0C0 and 0x4130EC98, active slot at 0x1002300 | No native LUT import or active slot was found | Use A:/FENESTRA/LUTS/NLOG, SLOG3, and LOG3G10, with per-Log selection and generation state |
| View Assist matrix and curve consumers at 0x402D8E54 and 0x402D8F98, with injection points 0x402D8EE4 and 0x402D9078 | The same class of View Assist consumers exists without a native 3D LUT | Project the software LUT through the C2.01 matrix, 33-point curve, 31-point curve, and cache invalidation path |
| H.265 Log3G10 uses tone 3 | Native Z6III tone dispatch covers only 0, 1, and 2; the ToneMode branch at 0x410A2444 maps anything else to the AUTO template | Keep both custom Logs on tone 2 and swap the curve rows at the producer (0x41127250 keys on cfg[+0x31]) and at the seventh-slot copies (0x411216B4 / 0x411258D4) |

The supporting analysis documents are LOG3G10_CURVE.md, COLOR_LUT_PORT.md,
LUT_CONSUMERS.md, DSP_PIPELINE.md, DIFF_Z63_ZR.md, and PORTING_ZR_TO_Z63.md.
The C2.01 audit in C201_DEEP_PATH_COVERAGE.md confirms that native DSP LUT and
R3D NE chains are absent on Z6III.

## Runtime behavior

The menu exposes N-Log, S-Log3, and Log3G10 through the existing Log row. The
display label is accepted only when the selected Log type agrees with
the active codec-specific tone key. A stale selection therefore falls back to
the stock label.

For H.265 10-bit video, a committed S-Log3 or Log3G10 preset also
activates the existing M1 conversion to S-Gamut3.Cine or REDWideGamutRGB
and the corresponding Nikon NCTG metadata. The shared callbacks check the
current movie format and tone. A LUT-derived recording curve keeps its
existing gamut and metadata policy, including the N-Log burn path that
borrows a custom curve slot.

During an active recording session, the verified hvc1 writer route keeps the
original size of a copied MOV colr payload and preserves the nclx range byte.
For the custom Log presets it emits unspecified CICP fields (2/2/2). The
Nikon NCTG name distinguishes the two presets. The route leaves missing or
unrecognized colr payloads alone and does not edit HEVC VUI.

The LUT folders are isolated by Log mode. The parser accepts a bounded cube,
keeps the active generation counter, and reports format, range, I/O, install,
and save errors to the LUT menu. Four routes are supported.

| Route | Monitor preview | Record curve |
|---|---:|---:|
| OFF | off | off |
| MONITOR | on | off |
| BURN | off | on |
| BOTH | on | on |

The 229-point table is indexed by scene light on a non-uniform grid
(node * 0.18 / 400), not by the Log code. The record curve is therefore
`LUT(log_curve[i])`, mixed with `log_curve[i]` by the strength; the N-Log input
comes from the formula Nikon publishes. Sampling the LUT at `i / 228`, as
earlier versions did, recorded 18 % grey far too dark. A curve carries only the
tone of the LUT, never its colour.

On BOTH the recorded picture already has the LUT tone and the display stage
comes after the Log curve (read from the code, not confirmed on a camera). The
plugin's View Assist record then adds only the colour of the LUT, and the
Port's own fallback tables step aside.

When a monitor route changes View Assist, the LUT path saves the current native
setting in its own slot. The explicit menu setting remains untouched and is
restored when the LUT route stops owning the key.

After APP_READY, the shared fx_z63_diag_dump_now interface writes
FENESTRA/DIAG.TXT with the active Log type, detected cave type, file type,
tone key and readback state, LUT file and slot state, route and error state,
View Assist mirror and native state, and Log cave read/write addresses. The
same function is used by the debug probe, so the fields have one format.

## Evidence

Host evidence is provided by the following fixtures.

* tests/test_z63_slog3_curve.py checks all 229 generated points against the
  OETF and checks monotonicity.
* tests/test_z63_item51.py compiles the runtime fixture. The fixture covers
  both custom curves on the tone 2 carrier, the seventh-slot swap, the three
  states (S-Log3, Log3G10, back to N-Log), stock slot 10/M1 probe, write
  failure, tone read failure, tone
  readback mismatch, Log rollback, LUT route behavior, and View Assist state
  preservation.
* tests/test_z63_video_interlock.py checks codec-specific menu and tone
  gating.
* tests/test_z63_log_display.py checks Log labels.
* tests/test_z63_log_diag.py checks the APP_READY call and diagnostic field
  contract.
* tests/test_z63_fenestra_gate.py checks the C2.01 gate and port integration.

QEMU cold boot and card packaging are separate acceptance gates. They do not
constitute physical-camera acceptance. A real camera run must verify the
active tone and curve fields in FENESTRA/DIAG.TXT after APP_READY.

## Real-camera re-test

Use a clean card package and keep the camera's original settings unchanged
before the first run. The test must remain within the no-Flash, no-NVM, and no
physical-card-write boundary for this worker.

1. Enable the extension gate and enter H.265 10-bit video.
2. Select Log3G10. Confirm that the menu label is Log3G10 and record a short
   clip without changing the LUT route.
3. Read FENESTRA/DIAG.TXT after APP_READY. Confirm log_type=2, tone=2,
   tone_read_ok=1, and tone_write_ok=1.
4. Place one valid cube in FENESTRA/LUTS/LOG3G10, select it, and test
   MONITOR, BURN, BOTH, and OFF one at a time. Confirm lut_active,
   lut_generation, lut_route, and va_native change as expected.
5. Repeat the sequence for S-Log3. Confirm log_type=1 and tone 2. Verify
   that a pre-existing native View Assist choice returns after LUT OFF.
6. Disable and re-enable the LUT feature and repeat the APP_READY check. The
   saved LUT state must restore without changing the user's explicit View
   Assist setting.

The real-camera result must be recorded separately from host and QEMU results.
This source change alone cannot claim physical-camera acceptance.
