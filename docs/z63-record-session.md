# Z6III C2.01 Open Gate recording session

`z63.record.session` is the Port-side ownership boundary for the experimental
H.265 3:2 path. It does not add a codec or a writer. It makes the stock id
`0x50` reservation, the geometry consumers, the stop path and the NCTG tag
agree on one session, then restores the stock reservation from the stock call
path when the session ends.

The behavior baseline is Z63-Ultra `73f9c74` / `113b2cb`, the official
Fenestra `c88c51d`, and the 12-10 Open Gate facts. This integration tree starts
at Fenestra `2986507` (the photo-color base). The public z63patch values are
treated as address/value facts; no z63patch implementation is linked into the
Port.

## Service

The Port publishes `camera.video.record_session` v2 (`FX_BIND_DEVICE`,
`FX_CALL_DEVICE`). The `prores_ctrl` WLM owns the reservation shapes, legal
H.265 3:2 choice rules, descriptor/writer rewrites, geometry, rate and NCTG
policy, and publishes them once with `POLICY`. Port validates the policy and
mechanically executes the stock calls; with no published policy the routes
fail closed to the stock reservation and geometry.

| Op | Result |
| --- | --- |
| `STATUS` | `Z63RecordStatus` (phase, token, handle, slot, count, cfg, result) |
| `BEGIN` | Arms a simulated legal session; refuses while movie state is nonzero |
| `STOP` | Releases the open reservation when no recording is active |
| `POLICY` | Publishes the 292-byte `FxZ63RecordPolicySet` against the status revision |

The service needs the ordinary Fenestra Port admission. A normal portable WLM
can open it as an `FX_BIND_DEVICE` when it declares `FX_SDK_BINDING`; the
exported SDK already includes the binding. The QEMU fixture calls the same Port
entry points from the guest debugger after the Port attaches because no WLM
worker is admitted in that fixture. It is the simulated legal session, not a
record key press, and it does not write a video file. The service is an
experimental frame, not a production camera recording control.

## Ownership and exit

Each binding lease has an `owner`, `generation` and 64-bit `token`; `ATTACH`
stores the token in the lease cookie. `BEGIN` binds the session to that
owner/generation/token, and `STOP` requires the same values. A second module
gets its own lease and its `STOP` returns `FX_STALE`; it cannot release another
module's reservation.

`DETACH` or `PANIC` from the owning lease is handled as follows:

- while `0xA03D857E0` reports recording, the provider does not touch the stock
  stop/release order. It clears the owner binding but keeps the geometry latch
  until the original stop calls the release hook at `0x40E709F0`;
- with recording idle, it releases the open reservation, verifies the flag and
  handle are zero, restores the NCTG pointer, and clears the session;
- a failed release returns `FX_BUSY` and keeps the lease/session for a retry;
  it never reports a clean detach with a live reservation.

`PANIC` keeps the lease cookie, because panic is not a detach acknowledgement.
The resource call rejects `q->arg[2] > UINT32_MAX`, so a truncated 64-bit
operation number cannot alias `STATUS`, `BEGIN` or `STOP`.

## Buffer ownership

Stock reserves five slots of `0x9F3400` through `0x41046A6C` from the only call
site `0x40E705BC`. The session writes `0xBB5600` into the id `0x50` record slot
`0xA02B5FC80` for that call only, passes count `4`, and restores the slot word
immediately. It latches only when the stock allocator returns the handle and
the pool node is exactly:

```
{ base 0xA04150358, size 0x2ED5800, slot 0xBB5600, count 4 }
```

The release hook at `0x40E709F0` clears the session when the stock release
clears `0xA041505FB` and `0xA04150650`. It does not reserve again behind the
app. The next stock reservation call makes the ordinary five-slot stock
reservation, which is the fallback path.

The stock pool accounts a `0x20000` header on the five-slot request
(`0x31C0400` observed) while the open reservation is the exact four-slot
`0x2ED5800`. The node identity check accepts either total for the same base,
slot and count; the slot and count fields remain the real ownership evidence.
The header is accepted only for the observed stock five-slot shape
(`slot=0x9F3400`, `count=5`). The open four-slot node must be exact; a
four-slot node carrying the stock header is rejected and falls back to stock.

The 31 required boundary records are represented by 27 route entries (the
NCTG pointer is a runtime data word and the four geometry values live inside
the three geometry tails):

- reservation `0x40E705BC`; release `0x40E709F0`;
- class pair `0x4105A6EC` callers and tail;
- registration/builder writer `0x40C71E68`;
- stop class `0x40CC493C`;
- readout leaves `0x4105EAD0` / `0x4105EB14`;
- rate selector `0x402FBE64`;
- geometry tails `0x4105D738`, `0x4105DCF0`, `0x4105DF5C`;
- NCTG tag pointer `0xA029936F0` (`0x40707244` stock).

Every adapter calls the stock function when the session predicate is false.
The geometry gates use the heap-published `FxZ63PortState.record` word, so a
boot without a session, a stock recording, or a stopped session never runs the
open values.

## Stop and failure behavior

`STOP` refuses while `0xA03D857E0` reports recording. With recording idle it
releases the open reservation, verifies the flag and handle are zero, restores
the NCTG pointer, and returns the session to idle. The next stock reservation
uses the stock slot and count. A failed reservation restores the slot word,
releases any partial handle, and asks stock for the five-slot reservation. A
lost handle or a malformed node is reported as `FX_INTEGRITY`; the Port does
not write the open values again.

## Remaining video paths

These rows stay disabled until their own owner-side evidence exists. No writes
are claimed by this change.

| Path | Stock dependency | Remaining gate |
| --- | --- | --- |
| ProRes 422 grades | `MovieFileType=4`, Type/Tone page, G2 saved grade, G4 published grade | grade and FourCC agreement per grade, encoder request and writer readback |
| N-RAW crop | `0x40D22220` row, `0x42B723B0` size/rate rows | 12-10 geometry, 6K bitstream cap, active source descriptors, stopped encoder/DMA |
| N-RAW bitrate | `core/nraw_codec_tiers`, TENC, remaining-time rows | 6,753,792-byte usable `+0x58` region and real high-entropy frames |
| RAW pre-capture | C15/C30 G11, `0x06000502`, half-press history, NEF writer | G11 live routing, release/writer coordination, NEF and paired JPEG readback |
| R3D NE | N-RAW encoder, `MovieFileType=6`, `NR3D` / `.R3D` writer | independent format selection, writer hooks and clean `.NEV` restoration |
| C40 | stock rate row `0x454FBA80` is 30/120/60/15 | release state and sensor timing; stays disabled |

C40 is not enabled in this change because no release-state or sensor-timing
evidence exists.

## Verification

The host fixture compiles `record_session.c` with a writable simulated Port
state and asserts arm, open reservation, stale/record-busy stop, release
cleanup, NCTG restore and the wrong-file-type refusal. The stock preimage and
route-table verifier reads the pinned C2.01 EG, the generated `z63_port.S`, and
the QEMU `control.json`; it expects the open node `0x2ED5800 / 0xBB5600 / 4`,
owner `STOP`, non-owner `FX_STALE`, truncated-op `FX_ARGUMENT`, and
`DETACH`/`PANIC` keeping the latch until the stock release.

The final integration Port is GCSV-enabled: 37 routes, with the ten existing
GCSV/IBS routes and the 27 recording routes. The GCSV/IBS host baseline and the
photo-color Unicorn replay pass against this tree. No recording key, real clip,
physical card or flash was used.

## Normal WLM entry

The `prores_ctrl` plugin (`dev-prores-ctrl-port-split`, version 0.3.0) opens
`camera.video.record_session` v2 together with `z63.prores`, publishes the
record policy from `plugins/prores_ctrl/src/prc_record_policy.c`, and closes
the binding on stop/detach. It never auto-calls `BEGIN` or `STOP`; the stock
reservation gate still enters the explicit or auto-eligible H.265 3:2 session
mechanically from the published policy. The older `examples/record_session`
probe was removed with this move.

The same path now completes in one QEMU run on the final Core/Port and the
2,685-byte WLM. The first `BEGIN` is `seq2/result 3` (`FX_CAPABILITY`) because
the stock movie profile at that moment is file type `2`, UHD size `2`, rate
`6` but movie mode `0`; `rec_choice_ok` requires mode `2`. With that one stock
field qualified (simulated menu state, not a record key), the retry is
`seq3/result 0` and the session arms with lease `0x1000000010001`. The stock
reservation call then produces the open node
`0x2ED5800 / 0xBB5600 / 4`; `STOP` releases it and clears the globals; the next
stock reservation is `0x31C0400 / 0x9F3400 / 5`. The run records 465
`fx_z63_session_invoke`, 449 `fx_service_dispatch` and 104 running QMP
samples, so the BEGIN/STOP are worker-driven rather than debugger calls.
Evidence: `<local-root>/out/fenestra-v1-next/video/REPORT-open-gate.md`
(outside this repository).

One non-blocking detail: `FxZ63RecordSession.handle` keeps the last handle
after `STOP`; the pool globals and `STATUS` are authoritative, and the session
is unbound (`bound=0`, `token=0`).

Fenestra source is under PolyForm Noncommercial 1.0.0 with `EXCEPTIONS.md`. z63patch is
AGPL-3.0-only and is not part of this tree or artifact.

## Paired exposure (`paired_hdr`) is not provided

`paired_hdr` keeps its catalog bit but is hidden, and the Port no longer
publishes `camera.video.paired_exposure`. That name used to point at this
recording session, whose operations are `STATUS`, `BEGIN`, `STOP` and `POLICY`;
the module expected "enable" plus a short and a long shutter time. Nothing in
the Port could change an exposure, so the switch could not work.

A module that looks up the switch of a hidden feature gets `FX_CAPABILITY`, so
an old `paired_hdr.wlm` left on a card shows no row.

Read from the C2.01 code (no camera measurement):

- the sensor task keeps one pending exposure record at `0xA03D79C7C` and hands
  it to the sensor driver from several places, among them `0x40F3F694`. The
  driver entry `0x4116A108` compares it with its context at `0xA02B03F90` and
  publishes changes through `0x41169AC0`;
- `0x4116D0B8` builds the sensor packets. Type 6 (register 5) appears to carry
  the integration time and type 7 (register `0x40`) the gain; both names are
  inferred from the data flow. `0x4116D570` sends them;
- all of this is one shared "current exposure". No stock movie path with two
  exposures per frame pair was found. The flag block at `0xA02B04130` looks
  like a pair selector but is a range check: the gain table at low ISO and the
  shutter time decide it, not the frame number.

The emulator cannot settle the rest: in photo live view it reaches
`0x4116A108` for each frame, in movie mode it does not reach it at all, and its
sensor and recording pipeline carry no real picture.

Missing before this can be built:

1. on a camera, in each movie mode: whether `0x4116A108` runs once per frame,
   and how many frames later the type 6 and type 7 packets take effect. If the
   two delays differ, one of them has to be sent early;
2. a way to keep auto exposure, focus, flicker reduction and live view from
   reading the alternating frames as a brightness change;
3. a mark in the file that says which frame is short and which is long, and
   proof that the encoder or the raw writer keeps both without smoothing;
4. a merge. No evidence was found that a stock block can combine two movie
   frames at frame rate, so the first usable step would be alternating frames
   merged on a computer, at half the frame rate.
