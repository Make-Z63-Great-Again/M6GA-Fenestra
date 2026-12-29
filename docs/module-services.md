# Generic module services

These services add reusable control and bulk-data paths to ordinary modules.
Open a named binding at version 1 through `fx_sdk_open`, consume the reply,
then call it through `fx_sdk_platform`. Service request/reply payloads remain
bounded by `FX_SERVICE_BYTES` (768). Large data belongs in a stream or validated
module memory. The headers define the wire structures and numeric operations.

## Providers and self information

`core.providers` supports QUERY, ENUM, LOOKUP, CALL and REMOVE. QUERY returns
provider ABI, metadata budget, used bytes and change revision; these byte counts
do not describe system-wide free RAM. ENUM takes the previous token as cursor.
LOOKUP matches a name, inclusive minimum/maximum versions and required feature
bits. CALL copies a `FxProviderRequest` followed by up to 752 argument bytes.

Native modules publish providers at runtime, without a core opcode/name
whitelist. A handler receives a stable 16-byte `FxProviderClient` containing ABI,
size, owner and generation. This is a value description, not a private core
owner object. Never retain a caller's request/reply pointers after returning.
Handlers may be concurrent and return a normal service result. A reply cannot
exceed 768 bytes.

Removal immediately rejects new calls and returns BUSY until in-flight calls
finish. Once inactive and drained (`!active && calls == 0`), a `Provider` slot
can be recycled for a subsequent publication with a fresh monotonic token.
Provider names are globally unique while active. Publication/removal wakes
existing clients; use LOOKUP again after a wake. No automatic dependency solver
or module-load ordering is implied. Published native code and contexts stay
pinned until restart.

`core.self`, operation 0, returns `FxModuleSelfInfo`: owner/generation, purpose,
entry ABI, image address/size, capabilities and target identity. It does not
export private core structure layouts.

## Z6III C2.01 camera events

Open `camera.events` v1 with `FX_SDK_BINDING`. Use the wire types in
[port_camera_events.h](../src/platform/z63_c201/services/camera_events/port_camera_events.h).
Each open instance has its own cursor and 64-entry ring. Reopening the same cached
handle shares its cursor. The Port serves up to 16 independent readers in RAM.
It samples the view and media flags at most ten times per second while subscribed.
When subscribed it also samples the active viewfinder/rear-LCD selector and
emits `OUTPUT` on changes.

1. Call `SNAPSHOT` (0) without a payload. The 32-byte reply sets the cursor and
   gives the sequence, recording session and phase, media flags, history capacity,
   live view and available event kinds (bit `1u << kind`).
2. Call `NEXT` (1) without a payload. Check the 24-byte reply's sequence and
   session before using its kind, key and value. On `FX_EMPTY` or `FX_BUSY` wait
   for a later worker tick. On `FX_STALE` or a sequence gap, take a fresh snapshot.
   A native task can drop a publication under contention. For lost settings or
   switches, query their respective services again. Close the handle on STOP.
   `SETTING_GET` (2) takes a 4-byte payload holding one DSID key (`0 < key < 0x10000000`,
   passed in `q->data`, since shared dispatch rejects non-zero `q->arg[3]` and the
   command itself checks `q->bytes == 4`); it returns a 4-byte value from the stock DSID
   getter after checking its site preimage, or `FX_ARGUMENT` for out-of-range keys and
   `FX_STATE` on preimage mismatch. `DISPLAY_GET` (3) takes no payload and returns 16-byte
   `FxZ63CameraDisplay {view, evf_selected, osd_ready, disp_state}` (`view` is the live
   view mode, `evf_selected` the active EVF selector byte, `osd_ready` the OSD module
   ready byte and `disp_state` the display state word). `kinds_mask` covers kinds 1..24.

`SETTING_FILTER` (4, optional for new modules) narrows only `SETTING` events to up to
32 DSID keys: pass `u32 count` followed by `count` u32 keys in `q->data` (`4 + 4*count`
bytes, each key `0 < key < 0x10000000`, `count=0` clears the filter). Non-SETTING
events still reach every reader. Setting a filter discards that reader's queued
events and resumes from the next matching event. Modules that never call
`SETTING_FILTER` receive every event, so existing v1 readers are unchanged.

`SETTING` events are now published after the shared low-level DSID commit function
(`0x410df484`) succeeds at all four stock call sites (`0x410df420`, `0x410df790`,
`0x410df88c`, `0x410dfb08`), covering both single-key setters and batch/mode writes
with one event per changed key (deduplicated by a 64-slot cache). Commits larger than
64 entries or with unreadable arrays raise the reader's stale indicator (`FX_STALE`)
instead of fabricating key/value pairs. Values remain readable through `SETTING_GET`.

| Event | Meaning of key and value |
| --- | --- |
| PREPARE, WRITER_OPEN, ACTIVE, REJECT | PREPARE starts a session. WRITER_OPEN carries the writer bit and cumulative mask. ACTIVE reports the confirmed writer mask. REJECT ends a rejected start. |
| DRAIN, ABORT, IDLE | DRAIN and ABORT carry the previous and finishing phases. IDLE carries the completed session ID. |
| FILE_CREATE, SPLIT | Successful movie-name create on the observed path, or the existing split callback's result in value. Neither confirms final file close. |
| PHOTO_PASS | Key is a processing step (0–4). Several passes may belong to one photo. Exposure and card completion are outside this signal. |
| SETTING, SWITCH | Published setting key and value, or a one-based catalog slot and requested next-boot state. Slot numbers can change on repack. |
| MEDIA, VIEW | Old and new media bitmasks or live-view modes. Unknown view includes periods without a reliable shooting screen. |
| FILE_OPEN, FILE_CLOSE | FILE_OPEN reports a successful local file open/create handle in key and a 31-bit path hash in value (bit 31 set means create wrapper). Path hashes may collide and paths are not retained; close correlates only by key. FILE_CLOSE reports handle in key and stock close status in value (0 = success). Both observe the local card-service wrapper, not direct core calls. |
| FILE_WRITE | Key is the file handle; value is the completed byte count on success (status bit 31 clear) or `0x80000000` when the stock write loop reported an error. Observed at the file-service write entry. |
| SHUTTER_KEY | Key is the merged shutter-key level (0 idle, 1 half, 2 full); value is the previous level. This is a key-state signal, not exposure start. |
| PHOTO_REQ, PRECAP | PHOTO_REQ reports the request mode word in key and stock request return code in value across the three direct shared-service request call sites. PRECAP reports the precapture parameter word in key and stock return code in value (0 = accepted asynchronously). Neither confirms exposure or file completion. |
| OUTPUT | EVF vs rear-LCD selector transition: key is old state (0 LCD, 1 EVF) and value is new state. Only published when both samples are readable. |
| OSD (22) | Published after the stock OSD enable/disable routines return: key is the OSD-ready byte (1 enabled, 0 cleared), value is 0. This is the OSD module ready flag, not proof that a particular overlay pixel is on screen. |
| GESTURE (23) | Touch forwarder mode 0 dispatch: key is `(x & 0xffff) \| ((y & 0xffff) << 16)` for contact 1 in touch-panel coordinates, value packs bits 0-7 active state (0-2), bits 8-15 gesture code (0-11; larger codes are not published) and bits 16-23 direction code. The full gesture payload is not decoded. Modes with `w0 != 0` return 0 immediately in stock and are not dispatched. |
| LENS_OP (24) | Lens command dispatcher entry: key is the raw operation word (0..0x16; larger values are not published), value is the first `u32` of the payload (0 when payload is NULL or unreadable). Payload layouts differ by operation and are not decoded. |

`SETTING` is also published from the stock DSID setter epilogue on successful commits
that bypass plugin gates (including menu-initiated changes). A small non-blocking
in-memory cache suppresses repeated identical values; keys whose cache entry is
evicted can be reported once more. None of these observation hooks reads or writes
the card, waits on a worker, or changes a stock return value. With zero subscribers
every hook jumps directly to the stock target. Paths are summarized to a bounded
31-bit FNV-1a hash of at most 96 bytes after a full-range readability check.

The media flags describe removal, formatting and power holds for file or settings
writes. They grant no write access. Removal may stop the worker before the last
notification. A master-off sweep, detach or panic releases subscriptions.

## Shared streams

`core.streams` registers, looks up and removes stream tokens. A stream is a
64-byte-aligned, module-owned writable range initialized with
`fx_stream_init`. The whole range must lie in validated writable image segments;
ordinary modules can reserve it in BSS. Registration does not map another
ordinary module's image or create arbitrary EL0 heap mappings. Native providers
access the same retained CPU address through the token descriptor.

`fenestra_stream.h` implements a single-producer/single-consumer ring with
fixed payload slots, a 192-byte cache-line-split header (3 × 64 B cache lines
separating immutable metadata, producer atomics, and consumer atomics), and a
32-byte per-slot descriptor.
Slot counts are powers of two. Producer/consumer claims carry epoch, position
and atomic nonces (`_Atomic uint64_t`) so a cancelled claim cannot commit a
later reservation. Cross-privilege EL1↔EL0 consumers should use the bounded
APIs (`fx_stream_produce_bounded`, `fx_stream_commit_bounded`,
`fx_stream_cancel_bounded`, `fx_stream_consume_bounded`,
`fx_stream_release_bounded`) with the registered `max_bytes`, which take a
single `volatile` geometry snapshot to prevent EL0 in-place `slots`/`payload`
inflation; `FX_STREAM_LOOKUP` also revalidates the live `FxStream` header
against the registered `FxStreamInfo`. Publishing a frame uses release/acquire
ordering; no per-frame service request is needed. Full rings return BUSY and
increment dropped attempts rather than overwriting unread data. Close blocks
publication and allows committed data to drain. `fx_stream_quiesced` concerns
ring claims, not external DMA completion.

Set `clock_id`/`clock_hz` before publication with `fx_stream_set_clock`.
Timestamps may use monotonic nanoseconds, the architectural counter or a sample
index. The default is nanoseconds at 1 GHz; a producer must actually supply that
unit or select another clock. `fx_time_scale` converts ticks without overflowing
the intermediate counter multiplication. Neither the ring nor registration
performs device cache maintenance. A driver must finish DMA/cache work before
commit and acknowledge all users before reinitializing storage.

## Time, logs and continuations

`core.time` offers absolute millisecond one-shot/periodic timers. QUERY returns
milliseconds and frequency 1000, plus raw counter/frequency when the profile
provides them. CREATE returns a token; ARM takes `FxTimerRequest`. POLL returns
cumulative expirations since the last ARM and the next deadline, aggregating
missed periods. CANCEL disarms; RELEASE disarms and permits metadata reuse
with a fresh token. Old tokens become stale. Expiration wakes the ordinary
worker's WAIT path (`fx_sdk_wait` with `observed = 0` returns the current
ticket immediately without sleeping). These are cooperative worker timers, not
hard IRQ deadlines.

`core.logs` offers per-owner structured records with sequence, time, severity,
owner/generation and up to 256 UTF-8 text bytes (`FX_LOG_TEXT`). Storage is
allocated lazily, defaulting to 256 records per used client (`FX_LOG_DEFAULT_CAPACITY`,
configurable via `FX_LOG_CONFIGURE` between `16` and `4096` records). QUERY reports
oldest/next/dropped; READ below oldest returns STALE so losses are visible. This is
separate from the legacy 128-byte last-log field and does not add a USB log-reader
command or stack unwinder.

`FxSdkBatch` in `fenestra_async.h` is a module-owned continuation: it submits
one request at a time and copies each result before reusing the exchange.
Cancellation drains an already submitted result, then prevents subsequent
commands. It is not a multi-request wire protocol or a task scheduler.

The shared extension registry has a lazy 4 MiB metadata budget. Timers reuse
released nodes and drained inactive `Provider` slots are recycled with fresh
tokens; stream metadata and published native code/contexts remain retained
until restart. Image and stream storage is separate from that budget. Hundreds
of installed modules do not imply hundreds of simultaneously active tasks or
unlimited RAM.

## Files and UI

`card.files` retains existing copied OPEN/READ/WRITE/CLOSE and 64-bit SEEK.
QUERY advertises available operations. READ_MODULE/WRITE_MODULE transfer an
entire validated image range directly through original file functions, without
768-byte copies. Return values include the actual transferred count and native
status. Partial transfers are valid; the caller advances by the returned count.
Both `"A:"` and `"B:"` file opens as well as `DIRECTORY_OPEN` handles share the
30-FCB `"camera.card.streams.a"` quota domain so modules cannot exhaust stock
RTOS FCBs.

OPEN also accepts `FxFileOriginalOpen` for original flags/attributes; these are
not POSIX flags. DIRECTORY_OPEN/NEXT/CLOSE enumerate the requested card directory
(defaulting to `A:\FENESTRA` when the path is empty) using raw unmodified
`camera.card.*` firmware bindings, returning real on-disk UTF-16/SFN names,
64-bit sizes, and original attributes—ordinary `.off` files are **never**
rewritten by general `card.files` calls (`.off` ↔ `.wlm.disabled` translation
is scoped strictly to Fenestra's module catalog). Relative paths resolve under
slot 0 `A:\FENESTRA\`, while explicit `A:/` and `B:/` paths address their real
physical card slots with no dynamic drive remapping. RENAME uses two validated card
names. Original rename semantics do not promise atomic replacement or
power-loss durability. Uncertain closes retain their resource and cannot be
blindly repeated. These adapters do not add stat, delete, fsync or internal
volume access; native extensions can provide additional protocols themselves.

UI remains the native PAGE/ACTION/CHOICE/SWITCH/DIALOG and document/edit system
with owner/revision/focus routing (`1 MiB` control and event budgets). Classic `FxUiControl` (v1, `384 B`) holds 48-byte labels and 8 inline options; `FxUiControlV2` (`672 B`, advertised by `FX_UI_CAP_V2_UTF8`) widens labels/text to 128 UTF-8 bytes (`FX_UI_TEXT_V2`) and inline options to 48 bytes, while `FX_UI_SET_OPTION` supports up to 32 128-byte UTF-8 options (`FX_UI_MAX_OPTIONS`). The `fenestra_ui_list_sdk.h` helper represents even larger selections using paged native ACTION rows with module-owned values, stable IDs and revision/serial fences. Documents (`core.ui.document/v1`) grow dynamically up to `4 MiB` with bulk buffer streaming; attach a document for long content. No raw touch/joystick device ABI is added.

## Audio providers

`fenestra_audio.h` and `src/audio.c` are an optional **module-side** provider
library. The core contains no codec, audio policy or physical PCM driver.
A native extension supplies `FxAudioDriver` operations and stream lookup,
then publishes any suitable provider name through the generic registry.

QUERY advertises directions, formats, rate/channel/period limits and operation
bits. OPEN binds a caller-owned stream to S16, packed S24, S32 or F32 periods.
START/STOP/STATUS/CONTROL/CLOSE govern the driver. BUSY leaves explicit pending
open/start/stop/close state so the same operation can continue. The driver must
make these retries continuation-safe. Changed OPEN parameters while pending
are rejected (`FX_BUSY`); a matching `FX_AUDIO_OPENING` continuation skips
`driver.query()` and `stream_lookup()` and invokes `driver.open()` directly so
transient capability-probe faults cannot stall bring-up (`AUDIO-03`). Acknowledged
CLOSE releases the device's owner; failed or pending operations retain it. A
running/starting/stopping device must stop before close — if `driver.stop()`
returns a permanent non-`FX_OK` error, the device intentionally remains
fail-closed in `FX_AUDIO_STOPPING` surfacing the exact driver error and blocking
`CLOSE` until stop succeeds (`AUDIO-04`). `FX_AUDIO_STATUS` propagates any
non-`FX_OK` `driver.status()` error directly with zero reply bytes rather than
synthesizing a partial status payload (`AUDIO-05`).

The helper validates format sizes and stream ownership and preserves client
identity by value. It does not program a Nikon audio controller, add a mixer,
handle headphone routing or infer microphone gain registers. Providers must
declare concrete controls and their units. Synthetic PCM tests validate sample
data transport and pending-operation lifetime; they do not qualify a physical
capture/playback path.

## Zero-copy multi-consumer frame broker (`FxFrameBroker`)

`include/fenestra_frame_broker.h` and `src/frame_broker.c` provide an optional
**module-side** zero-copy multi-consumer frame lease library (`FX_FRAME_BROKER_ABI = 1`,
zero Core arena cost) complementing SPSC `FxStream` (`ROAD-02`). One producer
publishes descriptors (`FxFrameDescriptor`, 56 B, valid sequences `1 .. UINT64_MAX - 1`,
with `UINT64_MAX` reserved as the terminal consumer cursor sentinel) into up to 64 slots
(`FX_FRAME_BROKER_MAX_SLOTS`) after completing DMA and cache maintenance; up to 16 subscribers
(`FX_FRAME_BROKER_CONSUMERS`) concurrently lease published frames under either
`FX_FRAME_POLICY_LATEST` (HUD/analyzer skips to newest) or `FX_FRAME_POLICY_ORDERED`
(recorder/encoder consumes sequentially with per-consumer drop counters). Each slot packs `[generation (30b) | state (2b) | active_lease_mask (32b)]`
into a single `_Atomic uint64_t` paired with a monotonic `issued_word` so every
acquired lease carries a unique one-shot `lease_token` within `(epoch, slot, generation)`:
the producer never overwrites an actively leased slot (returning `FX_BUSY` and
incrementing `dropped_publish` under backpressure), duplicate release of a copied
or stale lease always returns `FX_STALE` without consuming another consumer's
active lease, consumer subscribe/unsubscribe transitions use a 4-state `reg_state`
with monotonic `reg_gen` and `active_acquires` fencing, and
`fx_frame_broker_close()` + `fx_frame_broker_quiesced()` gate both backing-buffer
reclamation and broker teardown (once callers stop entering new APIs on the
pointer) on zero active leases, zero active publishes, and zero in-flight `active_ops`.

## Interactive shooting HUD (`FxHudDocument`)

`include/fenestra_hud.h` and `src/hud.c` provide an optional **module-side**
shooting HUD layout and input library (`FX_HUD_ABI = 1`, zero Core arena cost,
`ROAD-03`). Modules compose up to 128 typed widgets (`FX_HUD_MAX_WIDGETS`: `RECT`,
`LABEL` up to 96 UTF-8 bytes, `BAR` with horizontal/vertical fill and peak markers,
`HISTOGRAM` up to 256 bins, `IMAGE`, and `BUTTON`) across 8 explicit z-layers
(`FX_HUD_MAX_LAYERS`, starting with `UNDERLAY`, `METERS`, `WIDGETS`, `ALERT`).
`fx_hud_compile()` emits clipped, z-ordered `FxSceneCommand[]` records (including
`FX_SCENE_TEXT_UTF8` on canvases up to `8192×8192`) onto the existing
`camera.display.scene` ABI (failing closed with `FX_BOUNDS` if caller
command capacity is exceeded), while `fx_hud_handle_input()` performs reverse-z
topmost viewport-clipped touch hit-testing, opaque occlusion filtering for both
touch and keyboard/dial focus (`KEY_NEXT`/`KEY_PREV`/`DIAL_STEP`/`KEY_ACTIVATE`),
and separated visual `revision` vs. structural `layout_revision` gesture fencing
so same-revision `TOUCH_DOWN`→`TOUCH_UP` sequences and concurrent telemetry
meter updates complete cleanly while stale `TOUCH_UP` / `TOUCH_CANCEL` events
always release any active pressed state without touching Nikon's Setup menu
widget hierarchy.

## Z63 C2.01 motion capture, R4

The optional additions to `camera.motion.gyro` v1 use the existing clip ID and
`FxZ63GyroClipRequest`. Operation 17 with a zero maximum returns
`FxZ63GyroClipTiming`. Its validity bits distinguish missing observations from
a valid counter value of zero. File creation, the first and last accepted EVR
samples and the observed end of recording are counter observations. None is
an exposure timestamp. Operation 16 reads 1 to 32 records of 24 bytes each
from the same cursor as operation 12. Use one reader per clip. Records contain
an absolute counter, six signed 16-bit EVR fields in firmware order and a zero
reserved word. No acceleration, actuator position or gyro units are implied.

The format-specific size and rational rate are sampled at the first accepted
sample. Source 3 indicates the C2.01 recording setting, distinct from measured
PTS and from the EVR sample rate. Unsupported selectors leave the FPS unknown.
The header's legacy scale is not a measured calibration. A missed lock during
an identifiable active clip contributes to its loss count. Misses before
identification remain global. The ring holds at most 65,535 samples across
pending clips. A client must check dropped counts and timestamp coverage.

The owner can open a matching .tmp and .grt, each with its own handle. Only
closed successful writes can be renamed to the corresponding .gcsv and .graw
beside that clip. Closing an ambiguous wildcard handle is refused. Stop and
detach discard owned temporary files when media is available. Renames are
independent, so one completed file may survive a failure of the second rename.

## Z63 C2.01 motion history and correction results, R5

The existing video toggle remains off by default. The Port only observes
recording data after APP_READY and a successful attachment. The three new BL
routes call the stock functions once and preserve their returns. When inactive
they go straight to the original destination. The observer performs no media
I/O, allocation or blocking wait. A delayed return cannot be assigned to a
different clip or owner. File-create contention retains the observed boundary
tick and expected clip ID, including a new prepare event before the previous
stop is polled.

The optional queues are negotiated per clip on operation 17. Its timing
payload and value[0] are unchanged. The following fields describe the file
before any reads. Always release a clip, including after a partial read.

| value[1] | value[2] | value[3] |
| --- | --- | --- |
| 0 | no extension | no extension |
| 1 | history rows | history rows lost |
| 2 | history rows in low 32 bits, results in high 32 bits | loss counts in the same order |

- Operation 18 reads up to eight 96-byte FxZ63GyroMotionWire rows. A row
  joins to a raw sample by clip, zero-based index, ticks and six fields.
  Older batches can precede the primary row. A complete group of up to seven
  rows is published or dropped together. The history cursor must agree with
  both copy counters modulo eight. Compare the full fifteen words and exclude
  the slot being written. A valid count from 1 through 5 selects the newest
  suffix of the five triplets. Retain a conflicting count or unstable clock
  for inspection without inventing timed points. Bits 8 through 10 on v2
  primary rows carry the optional scale selector for the EVR input path.
- Operation 19 reads up to four 176-byte FxZ63GyroResultWire rows in v2.
  The counter is sampled at observation. The number of accepted samples so
  far is a watermark. It does not establish a frame or exposure match.
  During a tracked recording, a result may arrive before both the first EVR
  sample and the filename. Its watermark is zero and its counter can precede
  the sample range. Such rows are retained only for the same recorder session.
  A canceled take with neither samples nor a path releases its provisional
  rows without emitting an empty clip. Observed lock losses for a recognized
  session contribute to the v2 result loss count, including before its path.
  Unknown legacy takes still require a path or sample to identify a result.
  Kind 1 records the two signed mixer outputs and, when available, the
  33 bytes of corresponding inputs and the scale code. Kinds 2 and 3
  distinguish both synchronous electronic VR paths. Preserve the caller's
  cleared 132-byte result span and selected scalar parameters. The processed
  flag reflects the initial byte guard on the parameter block. Early returns
  are retained separately. Never export parameter pointers.
- Both operations use FxZ63GyroClipRequest, return their count in value[0]
  and have independent cursors. A successful zero count ends each section.
  Lock misses and queue losses are tracked separately from raw sample loss.
  Operation 13 discards unread rows on all cursors.
- The Port retains the queues for reuse. Pool 0 is shared with the stock
  movie path. Check its 2 MiB total and 1 MiB contiguous reserve before
  and after allocating a queue. An unknown budget admits no allocation.
  Keep 65,536 raw slots (1.5 MiB), up to 16,384 history slots (1.5 MiB)
  and up to 8,192 result slots (1.375 MiB). Each queue reserves one slot.
  Prefer compact history plus results over full history alone. On a tight
  budget try 2,048 history slots (192 KiB) and, when available,
  1,024 results (176 KiB). Full history can also use 1,024 results.
  Missing results leave history v1 available, without counting unobserved
  callbacks as lost results. Missing history leaves the full raw queue.
  Always check both overflow counts, even with complete raw samples.
  The raw header measures EVR observations, including repeated publications.
  Use history flags and timestamps to identify fresh observations.
  Actual memory pressure and post-recording latency need on-device validation.
- The portable module uses the raw temporary slot for .gvt to .gvr first.
  It commits each completed file independently. It can continue with .grt
  and .tmp once ownership of .gvt has been released. An unsuccessful media
  removal can leave a .gvt. The first error remains visible.

QEMU exercises the C2.01 field reader, history writer, mixing and electronic
VR functions with generated input and a simulated card. These observations
do not establish sensor orientation, calibrated units, exposure timing,
physical body or lens actuator motion, or the final crop trajectory.

## Z6III C2.01 video selection and recording start

On a supporting Port the native confirmation publishes the codec choice before
the next recorder request. Configuration I/O stays on the module task. Polling
events alone cannot establish which choice a recording consumed.

| Binding | STATUS value[3] | Optional operation 16 payload | STATUS value[2] after a manual confirmation |
| --- | --- | --- | --- |
| camera.video.quality v2 | VIDEO_MENU_SYNC_V1 | Descending 32-bit percentages, stock first | List index plus one |
| camera.video.prores v1 | VIDEO_MENU_SYNC_V1 | Validated four-grade RwprPolicyRecord | Grade plus one, HQ first |
| camera.video.codec_nraw v2 | FX_Z63_NRAW_MENU_V1 | One FxZ63NrawPolicySet with current revision, Fine tag and all four mappings | High 1, Fine 2, Normal 3, Basic 4 |

The new fields are only defined for successful STATUS replies on the owning
binding. Zero in value[2] means that no manual choice has been confirmed.
Older modules keep their event-driven operation. New modules on older Ports
must also use that path when value[3] does not advertise the extension.
Binding a table does not select a new grade. The module registers its controls
after the table is accepted. Detaching drops the binding and a new generation
must bind again.

For registered ProRes choices, the native page checks the menu binding
and reserves the video service before changing stock settings. A busy
registry cannot be treated as an unregistered HQ choice. The registry lock
is released before stock calls. If the registry is busy after the writer
accepts a grade, its checkmark and event are applied on the next registry
acquisition outside a batch, provided the same binding still exists.
Aborting a batch restores both the binding and its pending confirmation.
A concurrent detach from a different owner also clears its saved binding,
so a later rollback cannot restore a module that has already stopped.

The native page validates the stock setter
and readback, commits the writer grade, then invokes the original confirmation
and synchronization for a changed file type. The direct file picker uses
the original single key. The tone picker uses the stock ordered pair. HQ
can still clear a previously restored non-HQ grade while only part of the
option group is registered. If stock restoration fails, the fallback file
and tone pages omit projected controls. Without a registered group the stock
picker still owns HQ. These ordering checks do not verify live-view output.

Video choices cannot change while a take is being prepared or recorded. A
rejected native grade confirmation restores the stock file type and tone before
related events are sent. The N-RAW budget and duration hooks share one choice
and take identifier, so the first encoder request can invalidate an overlapping
idle update. High and Normal use the camera's stock budget. A late initial
LIST_SET or SET_VALUE cannot move a confirmed native checkmark. The module
saves the observed selection when idle and still owns its configuration.

Exercise the checked-in menu, service and replay suites with a release WLM.
Use a physical camera to verify live view, file contents and playback.

## Z6III C2.01 C120 selection readiness

The optional C120 JPEG standby request uses the existing `z63.raw.precapture` v1
CONFIGURE layout with a valid JPEG plan and both selection flags clear. The Port
checks the live settings, routes, HE compression, high-speed mode and recorder
state. SNAPSHOT returns one in `value[0]` only while standby remains authorized.
A module receiving an argument rejection from an older Port falls back to
configuring selected RAW modes only.

While the native picker still selects JPEG, standby leaves plugin updates and
switching available. An eligible RAW or RAW+JPEG pick can use the confirmed C120
release on its first frame. Each frame still needs a valid strip, sequence and
buffer. A new release, a failed check or disabled gate keeps the stock path.
Turning the feature off clears future authorization. Already marked frames retain
their original file plan through the last buffer return.

An atomic state word couples the plan to the picker attachment and revocation
generation. Clearing the plan advances the generation, even when it was already
empty. Service stop also detaches the picker. A configure or snapshot that races
such a revocation cannot publish its old state. Admission checks the generation
again after stock reads. Already marked frames still finish once and release
their slots. This does not fence the time after the final admission check or
invalidate a request queued before it entered the service.
