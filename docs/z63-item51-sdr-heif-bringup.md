# Z6III C2.01 SDR HEIF on Alpha 5

The previous camera retest reported a stuck SDR-J selection. The plugin also
records a failed HEIF capture. Neither record contains a trace tying a specific
failed frame to a particular builder or writer. The older menu fix commits SDR
on selection. The previous capture hook only covered snapshot conversion.

## Where the format changes

The original still builder at `0x40EAA3D8` writes its own quality combination
and mode at `0x40EAACF8` and `0x40EAAEB0`. Its dimension call precedes the mode
store. It can therefore produce JPEG without visiting the snapshot hook. The
first downstream mode check in this caller is at `0x40F78568`. The Port now
checks four installed BL routes and their stock instruction preimages. It also
requires the existing stock setter route for quality and tone notifications.

| Call site | Stock target | Port action |
| --- | --- | --- |
| `0x41051CDC` | `0x410520B0` | Check the loaded snapshot, then continue the stock dimension call with both arguments intact. |
| `0x40F78474` | `0x40EAA3D8` | Let the builder finish. Require success, the same bound context and a fresh numbered job with no attached primary or file. |
| `0x40E941DC` | `0x40E5FAE4` | Call the synchronous encoder once and observe its boolean return. |
| `0x40E9421C` | `0x40E5FEF0` | Call stock stream copy once and observe its boolean return. |

Only JPEG mode zero can change to one, in the local context. The selected
quality must agree with the captured combination. Only 3 (compressed) and 0
(NEF plus compressed) qualify. The job, snapshot, RAW settings, filenames,
writer arguments and queue remain stock. A late shared request cannot establish
ownership. The Port neither queues one nor holds any request pointer.

The status and report remain 24 bytes each on `camera.photo.tools` v2. Core ABI
3 is unchanged. Both peers must support `FX_Z63_PT_F_SDR_CONFIRMED` (8192).
This replaces the compressed-output bit (1024) and the earlier standalone
selector bit (4096). Mixed Alpha 5 pairs keep stock Tone mode. The last REPORT
word echoes 8192 for HEIF, including a paused choice, and stays zero otherwise.
A legacy HEIF report is rejected. Only a confirmed report can arm HEIF. A failed
tone update is read back and rolled back, with a later RESTORE if necessary.
Switching to JPEG disarms before the next report. Stock HLG and RAW-only cancel
the choice. Recording, high-speed release and full-frame RAW preservation pause it.

The menu retains only the latest absolute SDR target. Clicking Off or changing
the target disarms immediately. An older UPDATE cannot replace a queued click.
Gate, setter and capture callbacks can revoke HEIF between polls. The next
STATUS withholds eligibility, and the WLM retries a hide until it succeeds or
the handle expires. A busy hide cannot turn into a show while stale input remains.
An interrupted HEIF publication withdraws the preference and preserves the crop.

The Port retains only the latest converted job's sequence. A matching failure
atomically blocks new overrides and sets `SDR_FAILED`. The WLM withdraws HEIF
on its next status poll. The original return and cleanup path are preserved.
Late failures from superseded shots, unnumbered snapshot-only work and card or
writer failures cannot be attributed by this mechanism. The stock caller sets
its completion byte even after a copy error. It does not prove a saved file.
There is no retry or attempt to rewrite an in-flight frame as JPEG.

## Stock SDR row and production callbacks

With the original Alpha 5 selector and the menu projection dependency alone,
group 2 page 45 still contained `0x2E18`, `0x2E19` and an appended menu2 row.
The photo initializer supplied no policy callbacks. The reserved-page branch
also bypassed the override for `0x700D`. The original SDR row could only set
tone zero or stay on the page. The unused open callback itself requested JPEG.

The paired Port binds only SDR to the existing `phototls.sdr` choice. The
toggle and choice have separate menu leases but must share their owner and
generation. Projection excludes that exact choice from appended rows. A missing
binding leaves the stock page intact. The image and area overrides remain off.

| C2.01 evidence | Paired behavior |
| --- | --- |
| Page 45, entry `0x406257E0`, SDR row `0x2E18` at `0x43EAC28C` | Keep the original page callbacks, row ID and HLG row. Distinguish a pending choice, a suspended choice and the effective format. |
| SDR event table `0x43F0B660` | Rebind only `0x2B3` and `0x2CC` to enter the two-choice child. The latter retains predicate `0x403C2D14`. The stock split-action table at `0x43E69C98` also sends this pair to a child and the other pair to history. |
| SDR `0x2B8` and `0x2DB`, HLG table `0x43F0B880` | Keep the original SDR setter `0x406259E8` and HLG setter `0x406259F8` with their history transitions. Opening the format child writes neither tone nor format. |
| Child `0x700D`, JPEG `0x7F73`, HEIF `0x7F74` | The stock cursor and mark routines receive the absolute choice from the current menu lease. Back returns to 45. Acceptance checks the actual page, selected row, gate, current lease and revocation counter before queuing an absolute target. A failed condition vetoes navigation. |

An open child cannot reuse its binding after a hide, unload, loss of eligibility
or gate cycle. A busy JPEG reversal revokes HEIF even when the menu mutex cannot
be acquired. A successful selection returns to 45. The WLM issues WRITE_TONE
and REPORT asynchronously. The confirmation applies only to the SDR format.
HLG files use the original HLG path.

With photo_tools 0.1.4 the child cursor and checkmark follow the selected
row even on immediate re-entry. The parent shows a pending or paused state
until a confirmed report authorizes the format. The child never arms a shot.
Reconfirming the effective or paused HEIF selection leaves the existing report
and any tracked job intact. JPEG still disarms immediately. C15, C30, C60 and
C120 can retain an SDR preference without requesting a stock tone change.
They do not authorize a HEIF conversion. RAW-only and stock HLG still revoke
the preference. The WLM services overdue polls by deadline so a slow worker
cannot continuously preempt the menu with switch reads.

**Native UI acceptance remains blocked.** The replay invokes the actual entry,
condition and action pointers and checks next-page IDs. It supplies page shells,
input events and GUI state, and intercepts widget marking and drawing. Physical
keys, touch input, on-screen focus, redraw, history and i-menu parity still need
camera verification. No separate i-menu binding is claimed.

## Repeatable host evidence

Set `FENESTRA_Z63_ORIGINAL` to a local read-only C2.01 image. With LLVM and
Unicorn installed, run `python -B -m unittest -v tests.test_ms_photo_af_overlay tests.test_photo_sdr_stock tests.test_z63_milestone2_host`.
The replay uses the feature's AArch64 gates and C helpers with host service
stubs. It models the installed branches in memory, with no full Port build.

- The still builder reads the effective quality vector separately from the
  configured quality. A mismatch or builder failure leaves mode zero intact.
- The DCF planner reads the combination and mode at offsets `0x28` and `0x90`
  relative to `ctx + 0x26C`. Replaying stock naming and container dispatch
  yields JPG/type 0/job 0 or HIF/type 1/job 3. Paired NEF retains type 2/job 1.
  RAW-only plans only NEF. The stock descriptor format changes from 0 to 3.
- Mode one selects the synchronous call. The initializer receives `param + 8`
  and writes 1 at offset `0x10`, yielding `param + 0x18`. The descriptor reads
  this as a flag. This is an initialized constant, independent of the mode word.
- Injected codec failure skips copy. Injected copy failure revokes the next
  override. A stock HLG failure does not claim an SDR shot. A separate BMFF
  window passes a synthetic pointer and byte count to the item writer after
  successful initialization and skips the call on initialization failure.

The fixture supplies settings, memory, RTOS results, capacity estimates and
codec results. It does not run the sensor, hardware encoder, all tasks end to
end, or card I/O. Check the installed build and actual files using
[the camera checklist](z63-item51-sdr-heif-realcam.md) before release.

## Replay an integrated pair

Use the external Alpha 5 fixtures with Unicorn and LLVM on PATH. Set `$py` to
the Python 3.12 executable.
Set `FENESTRA_Z63_ORIGINAL` to the read-only C2.01 member. From the integrated
Port checkout, set `$plugins` to the plugin checkout, `$port` to the directory
containing `build.json`, `port.elf` and its matching Port binary, and `$fixtures`
to the directory containing `joint.py`, `sweep.py` and `busy.py`. Set `$core` to the
frozen ABI 3 directory used for this Port (`core.json`, `main.bin`, `main.elf`).
Use a freshly compiled `photo_tools.wlm` with its adjacent `module.json`.
Leave assertions on.

```powershell
$env:JOINT_SDK = (Get-Location).Path
$env:JOINT_WLM = (Resolve-Path (Join-Path $plugins 'build/photo_tools/photo_tools.wlm')).Path
$env:JOINT_PORT = (Resolve-Path $port).Path
$env:JOINT_CORE = (Resolve-Path $core).Path
foreach ($case in 'native', 'joint', 'sweep', 'busy') {
    & $py -B tests/replay_photo_sdr_native.py $fixtures $case
    if ($LASTEXITCODE) { throw $case }
}
& $py -B tests/replay_photo_sdr_transitions.py $fixtures
if ($LASTEXITCODE) { throw 'SDR transition replay failed' }
```

Check the printed paths and manifest IDs. The adapter compares both ELF text
sections with the loaded binaries and runs the frozen menu builder and linker.
It uses the original fixture's WLM transport, busy injection and reversal sweep.
Its click and restoration assertions follow the two stock rows. Running the old
scripts directly still asserts a third row. Use case `before` with the preceding
4096 pair to reproduce that layout. Use `mixed` with one preceding peer at a
time to verify stock-only fallback. Reset both paths before the normal cases.

The fixture expects Alpha 5 slot offsets, menu mutex and row order.
Recheck those assumptions if the integrated
layout changes. The five joint cases and 48 reversal offsets must pass. After
nine busy hides, shot 70 must plan JPG and only a new click may select HIF for
shot 71. The transition replay checks five worker phases against six changes,
including the interval before GATE_SET. It models the setter notification and
the shot paths separately. No Core boot or physical file write occurs.
