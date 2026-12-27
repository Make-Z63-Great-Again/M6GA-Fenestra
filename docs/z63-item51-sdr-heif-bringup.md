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
checks four installed BL routes and their stock instruction preimages.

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
3 is unchanged. The WLM requires the new `SDR_COMPRESSED` status bit and the
existing permission, wiring and preimage checks. The native Tone mode row
requests SDR for either format. Only a confirmed report can arm HEIF. A failed
tone update is read back and rolled back, with a later RESTORE if necessary.
Switching to JPEG disarms before the next report. Stock HLG and RAW-only cancel
the choice. Recording, high-speed release and full-frame RAW preservation pause it.

The Port retains only the latest converted job's sequence. A matching failure
atomically blocks new overrides and sets `SDR_FAILED`. The WLM withdraws HEIF
on its next status poll. The original return and cleanup path are preserved.
Late failures from superseded shots, unnumbered snapshot-only work and card or
writer failures cannot be attributed by this mechanism. The stock caller sets
its completion byte even after a copy error. It does not prove a saved file.
There is no retry or attempt to rewrite an in-flight frame as JPEG.

## Repeatable host evidence

Set `FENESTRA_Z63_ORIGINAL` to a local read-only C2.01 image. With LLVM and
Unicorn installed, run `python -B -m unittest -v tests.test_ms_photo_af_overlay tests.test_photo_sdr_stock`.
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
