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

H3 records a coherent packet and its arrival tick before acquiring the
stream lock. A 16-entry FIFO bridges short periods of contention. It is
drained under the stream lock at a publication or lifecycle observation,
including stop. Entries are tagged with lease, recording session and
clip. No video callback, frame divisor or interpolation is used to create
samples. The producer is still the stock motion service. Its upstream
frequency, device clock and physical sensor mapping are not guaranteed.

The GRAW2 row size and the original four flag bits are unchanged. H3 sets
bit 15. When bit 13 is set, bits 4–6, 7–9 and 10–12 contain unsigned deltas
since the preceding stored packet, respectively at a control call, the
three known event-17 submission calls combined and a request timestamp
call. Seven means at least seven. Bit 14 is reserved. The first row has no
delta. A failed exclusive counter update disables subsequent deltas until
reinitialization. These are independent call observations, not synchronized
transactions. They neither issue requests nor change the stock schedule.
Readers that reject high flag bits need updating.

H4 sets both bits 15 and 14. Read the history index as slot & 7. The
176-byte row still contains the complete 144-byte reply, with no generated
samples. Bit 13 validates the interval. Clear means unavailable (including
the first packet and sequence gaps), and all count bits must be zero.
For a valid interval decode ((slot >> 3) << 9) | ((flags >> 4) & 511).
Values from 15552 onwards are reserved. From least to most significant,
take successive remainders and divide by the corresponding radix.

| Radix | Counter, least significant first |
| --- | --- |
| 4 | Frame parameter callback (same counter position as P1) |
| 4 | Event 62 dispatch |
| 4 | Event 62 enqueue attempt |
| 3 | Request timestamp |
| 3 | Event 17 submission C |
| 3 | Event 17 submission B |
| 3 | Event 17 submission A |
| 3 | Control call |

The highest digit value in each position is a lower bound. A, B and C
correspond to the submit_a, submit_b and submit_c routes. Each gate makes
at most four exclusive-store attempts, then marks a counter fault and
continues to the original callee. The producer consumes that fault into
a generation number carried with the packet. A committed row crossing a
generation boundary supplies a new baseline. Queued earlier rows retain
their own validity. Counts may straddle concurrent updates. Event 62 can
be coalesced, and a submission does not establish that a request succeeded.
These counters describe software activity and cannot measure sensor ODR.
Use an H4-aware reader before interpreting the high bits.

H6 keeps the packet, timestamps and row width. With flags masked by
0xe000, 0x4000 denotes an H6 baseline and 0x6000 a valid interval.
For valid intervals, decode ((slot >> 3) << 9) | ((flags >> 4) & 511)
as the following mixed-radix digits from most to least significant.

| Radix | Interval count |
| --- | --- |
| 3 | Command 7 with the C callback |
| 3 | Command 8 with the state 1 callback |
| 3 | Clock read on the event 62 wake path |
| 3 | Event 17 submission C |
| 4 | Upstream scheduling call |
| 4 | Event 62 enqueue |
| 4 | Event 62 dispatch |
| 3 | Frame parameter callback |

The maximum digit is a lower bound. A baseline carries no interval.
State 1 can be scheduled after every other C completion in one mode.
This can explain additional event 62 traffic without a corresponding
C payload. The upstream call can have multiple callers and the wake
site does not cover every enqueue. Neither measures physical sample
rate. H6 observes existing calls without issuing sensor requests or
synthesizing samples. Use an H6-aware reader.

H7 moves six counters to distinct calls of the common scheduling
wrapper. Row width, request timestamps and sensor payload are unchanged.
Flags masked with 0xf000 give 0x1000 for a baseline and 0x3000 for a
valid H7 interval. Decode ((slot >> 3) << 8) | ((flags >> 4) & 255)
as eight base-three digits, most significant first. The six direct
calls in order are 40f59238, 40f59754, 40f5bfd8, 40f7ca6c, 40f8089c
and 41063328 (hex), followed by the common call at 4106133c and
the frame callback. Each 2 means at least two. Check for saturation
before comparing totals. Calls can cross an interval boundary.
A mismatch could indicate indirect callers or concurrent updates.
The first row carries no delta. H7 never creates additional requests.

H8 traces the scheduling predicate used by the active H7 caller. The
sensor payload, timestamps, row size and request policy stay unchanged.
Mask flags with 0xf800. A baseline is 0x0800 and a valid delta is 0x2800.
Unpack ((slot >> 3) << 7) | ((flags >> 4) & 127) in the following
mixed radices from most to least significant. Codes above 3455 are
reserved. Read the history slot as slot & 7.

| Radix | Count during the interval |
| --- | --- |
| 4 | Evaluations on the selected path |
| 3 | Even inputs to the (2,0) divisor and residue pair |
| 3 | Odd inputs to the same pair |
| 3 | Negative predicate decisions |
| 4 | Requests at the selected call site |
| 2 | Elapsed-time comparison reached |
| 2 | Standard table index 20 or 21 observed |
| 2 | Alternate table observed |

The maximum digit gives a lower bound, so binary digits indicate presence.
The shared predicate's inner calls are attributed by the saved caller LR
in its verified C2.01 stack frame. The pair is read from the predicate's
local output buffer before the remainder test. An even input can still be
rejected by a later condition, and a positive decision can be inhibited
before the request. Epoch changes and nonconsecutive sequences reset
the baseline. None of these counters measures sensor hardware ODR.

H9 accepts additional odd-frame requests only on the measured high-speed
path. The predicate marks its caller's cleared padding byte for a positive
odd input with standard table index 20 or 21 and divisor/residue (2,0).
Reaching the elapsed-time comparison cancels the candidate. The next
call clears the marker and preserves the arguments to the stock status
sink. Only the local byte reloaded by the request branch can change.
The native inhibit check remains in place. Other callers, the global
table and the sensor's configuration are unchanged.

Admission requires an active packet stream, a tracked recording, an
opened clip with a fresh packet, and a setting of 240000/1001 or 200/1.
At most one extra opportunity is granted per new publication. Contention,
a recorded clip drop, occupancy at or above three quarters or STOP leaves
the native decision in effect. There is no retry or synthetic packet.

A GRAW2 H9 clip starts with a baseline whose flags masked by 0xfff0
equal 0x0400. Further baselines use the same marker. For valid rows
(flags & 0xe000) == 0x2000. Decode ((slot >> 3) << 9) | ((flags >> 4)
& 511) with the eight H8 digits followed by a radix-four admission
count as the least significant digit. Codes above 13823 are reserved.
The original rejection count still reflects the stock status sink.
Count admissions, actual requests and published packets separately.
Use an H9-aware reader. Hardware throughput requires a camera test.

H10 keeps H9 scheduling and GRAW2 unchanged. For an owned raw temporary
whose first write is a 144-byte M6GAGRY2 header, FILE_WRITE returns 64
in value[1] on success when the packet ring is available. Older clients
can ignore the offer and continue with CLIP_PACKETS and FILE_WRITE.
New clients fall back to that path if the offer is absent.

WRITE_PACKETS (21) accepts a finished clip ID and a limit of 1 to 64.
It consumes up to that limit in order into one aligned 11,264-byte
buffer under the stream lock, then releases that lock before synchronous
card I/O. The service lock protects the buffer. The reply carries the
transferred packet count and cumulative count, with no payload. A short
write invalidates the temporary. After a successful transfer, ordinary
packet reads and file writes cannot resume for that open file. The
client closes and renames only after confirming the entire clip.
Power loss before completion can still leave no usable sidecar.

The H1 packet source for `camera.motion.gyro` v1 uses a publication-complete
callback, independent of video observations. Recording state still selects
the clip. Operation 17 advertises source 3 in value[1], packet count in
value[2] and zero in value[3]. Operation 20 consumes 1–4 whole publications
per clip request. Release discards unread packets. The shared 1.5 MiB ring
holds 8191 pending packets. Busy, inconsistent or full captures can lose
packets. Inspect both drops and sequence continuity.

The H1 writer emits only GRAW2. Its 144-byte header is the eight-byte magic
`M6GAGRY2`, clip metadata and timing. Sample counts now count packets.
Scale and reference FPS are unset. Each little-endian 176-byte row holds
three u64 counters (arrival, stock stamp and preceding stamp), a u32 sequence,
u8 history count and slot, u16 flags and the unmodified 144-byte publication.
Masks 1, 2, 4 and 8 indicate matched history, valid suffix, sequence break
and timing break. Only the last count of five triples are verified with mask 2.
Neither packet cadence nor history counts establish the sensor clock or units.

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

### H11 high-speed motion experiment

The existing module worker may call a body-specific optional poll between
WLM invocations. Only the running gyro owner and generation may consume an
ordinary high-speed request timestamp. The cleared slot and a compare and
exchange prevent a second notice on the same grant. This uses the existing
worker delay with no spin loop, sleep or transmission in a capture callback.
A current recording, matching named packet clip, a saved packet newer than
the grant, no recorded drop and less than three quarters of the ring are
required. Only the 200/1 and 240000/1001 video settings participate.

The target is 2,500 or 2,085.42 microseconds after the ordinary request,
with 550 microseconds tolerance. An expired opportunity is skipped. The
worker checks mode 1, the installed callback, the active substate and the
pending and busy bytes before invoking the normal event 2 notification.
The firmware owns event 62 dispatch and command 7. Never infer physical
sensor rates from a notification or command attempt. The dispatcher may
coalesce notices. A late worker can miss every window.

The GRAW2 header, packet bytes, clocks and H9 baseline remain unchanged.
H9 intervals without new activity keep their original encoding. For codes
13824 through 15551 subtract 13824 and decode most significant first using
radices 3,3,2,4,2,2,2,3. The digits count evaluations, ordinary request
calls, odd admissions, eligible polls, in-window polls, unavailable queue,
extra notices and command 7 attempts. Each digit saturates at radix minus
one. As before, do not difference counters across a fault or sequence gap.

### H12 motion poll windows

H11 camera recordings showed many intervals with a poll outside the
narrow window and other intervals with no eligible poll. H12 uses
1,500 to 3,300 microseconds at 200p and 1,300 to 2,800 at 240000/1001.
These are experimental bounds on the time since the ordinary request.
The worker does not wait for the opening edge. A late poll retires the
grant. A new evaluation cancels the previous opportunity even if the
new frame is inhibited. The queue state, current clip, fresh publication,
lease, drop and occupancy checks remain mandatory. The notice is still
limited to one per ordinary request, with no change to other frame rates.

For H12 codes 15552 through 16127, subtract 15552 and decode most
significant first with radices 3,2,2,2,2,2,2,3. These fields record
ordinary calls, early polls, late polls, polls waiting for fresh data,
polls inside the window, queue unavailable, extra notices and command 7
attempts. One-bit fields mean at least one occurrence during the interval.
They can overlap. Polls outside a five millisecond observation horizon,
when the stream lock is unavailable or before a clip qualifies need not
leave a trace. Do not use notification totals as a count of received
packets. Preserve the GRAW2 layout and H9 diagnostic fallback for
intervals with no new activity.

### H13 guarded late notice experiment

In H12 camera traces, many ordinary request groups had a late poll but
no eligible poll. Very few only had an early poll. H13 keeps the H12
opening and tests a later deadline at 3.75 ms for 200p and 3.00 ms for
240000/1001p. The deadlines refer to the ordinary request, not delivery
of its reply. The remaining nominal margin is not a scheduling guarantee.

A busy poll on the same grant blocks the extension. The extension also
requires two more saved packets after the preceding notice in this
recording. This is a progress check, not attribution of individual
replies. The original window remains usable. The owner worker still
consumes at most one extra opportunity. No timer, spin or completion
callback issues a request. A missed or merged request adds no data.

Codes 16128 through 16271 identify intervals with a notice in the
extension. Subtract 16128 and decode the H12 digits with radices
3,2,2,2,2,3, omitting in-window and extra-notice digits, both implicitly
one. The normal and extended notice counters are separate. A late poll
means past the applicable deadline, including any shortened by the
progress or busy check. All earlier codes keep their original meanings.

### H14 wake on a newly committed ordinary packet

H13 traces showed the late interval often overlapped the next ordinary
request marker. The counters cannot attribute such a reply to either
request. Keep the H13 timing and progress limits. When the gyro owner
polls before its ordinary packet has been saved, allow that worker to
use the existing one-tick event wait instead of an unconditional delay.
The wait ticket precedes the poll. The native wait object persists across
session reload. Other owners and ineligible recordings keep their pacing.

Only a matching, newly saved packet inside the original H12 window may
signal the registered wait. Check lease, worker identity and generation,
session, anchor, slot progress and drops under the stream lock. Consume
the registration once. Signal after unlocking. Native task and IRQ
signals only advance the ticket and set the event. The callback neither
executes module code nor requests sensor data. On timeout or missing
native event support the worker returns to the usual polling loop.
On every poll the owner must still pass the normal stream, queue,
deadline, and single-use grant checks before sending a notice.

Codes 16272 through 16343 identify normal-window notices on a grant
marked for packet wake with no busy count in that interval. Subtract
16272 and decode radices 3,2,2,2,3 for ordinary requests, early, late,
waiting for fresh data and command 7. In-window and extra-notice digits
are one and busy is zero. Busy intervals retain the prior complete
diagnostics. Tail codes retain precedence. This gives a lower bound on
notices associated with a wake, not a count of delivered events, CPU
scheduling decisions or additional replies. Packet format is unchanged.

### H15 rate families and paired grants

The nine verified ordinary rate selectors have two targets. For 25, 50
and 100 fps, schedule up to 12, 6 and 3 publications per ordinary
request. For 24000/1001, 30000/1001, 60000/1001 and 120000/1001 fps
the corresponding limits are 15, 12, 6 and 3. These totals include
the ordinary request and yield nominal rates of 300 and 360000/1001 Hz.
Use the active recording setting only. Unknown and slow-motion codes
do not qualify.

At 200 and 240000/1001 fps the target ratio is three packets per two
ordinary requests. Each pair can spend at most one extra notice. If
the first opportunity is missed, only the second frame's own window
can be used. No credit accumulates across pairs. A qualified worker can
register ahead for the following grant with a bounded lifetime. An
extra reply with no new ordinary grant cannot spend this registration.

For slower modes a worker poll selects just the current time slot using
the original grant clock. A subsequent slot requires both a larger saved
count and a later packet arrival than the preceding notice. A gap does
not trigger catch-up. Frame evaluation, inhibition, missing data, stream
state, media, queue and buffer checks continue to constrain the worker.
Only the native worker sends notices. The packet hook can signal an
existing wait but never provides synthetic replies or timestamps.

The GRAW2 layout is unchanged. Codes 16344 through 16379 describe the
subset of wake-associated notices registered before the new grant with
no late or busy marker. Subtract 16344 and use radices 3,2,2,3 for
ordinary, early, waiting and command 7. The implied in-window and extra
notice digits are one. These are already part of the H14 wake and H12
extra totals. Rates are scheduling targets. No internal sensor rate,
uniform spacing or physical data delivery is implied.

### H16 delayed poll handling

H15 camera data showed missing second notices at 120p, and fewer
than the intended one extra opportunity per two ordinary requests at
240p. Keep the H15 rate targets, input checks and minimum separation.

For 24 through 120p, when rounding would leave exactly one unused slot
behind, keep it eligible for another quarter step. Check the remaining
frame budget twice. Leave a minimum separation plus one eighth of a
step before the final deadline. A later notice still requires a newly
saved packet with a later arrival time and a new time slot. No loop
replays old work. Fully elapsed opportunities remain missed.

For 200 and 240p, an unused notice in the preceding pair can be used
only in the next pair. This second notice requires the second ordinary
grant, two new saved packets since the first notice, a newer timestamp,
and the standard window. After using both notices the next ordinary
grant must stand alone. No debt accrues during inactivity, and there is
no carry across sessions or format changes. The cumulative budget stays
at most one notice per two ordinary grants rounded up.

GRAW2 codes 16380, 16381 and 16382 report a subset of these adjustments
with exactly one command 7, an in-window extra notice and no other
ordinary, early, late, waiting or busy marker. They retain ordinary
worker, wake-associated and prearmed attribution respectively. All
other intervals retain H15 encoding. These occurrences are already
included in extra-notice counts and do not establish receipt. 16383
remains invalid. No synthetic data or timestamp is written.

### H17 earlier request windows

At 120p, allow the first extra slot to open up to 400 microseconds
before its previous rounding boundary, subject to the existing 1.3 ms
minimum from the ordinary request. Later slots use their existing
schedule, reply gate and deadline. The H16 adjustment code also covers
an early first-slot notice that meets its existing encoding conditions.

At 240p, start the notice and packet wake windows at 1.2 ms. The closing
times, queue preconditions, paired budget and new reply checks remain
the same. Neither change changes packet timestamps or contents.

### H18 slow-shutter cadence

At nominal 50p or 59.94p the ordinary request can recur every two
frames. Two consecutive intervals within 10% of twice the nominal period
select a 12-slot budget, including the ordinary request. Both the wait
deadline and the worker use the measured cadence. An intervening grant,
a normal interval, a recording change or a mode change breaks the streak.
An evaluation still revokes the current grant. This does not override
inhibition, change video settings, synthesize samples or guarantee sensor
output. Packet arrival and queue checks remain mandatory.

### H19 recording windows

For nominal 50/60p, one interval within 2.5% of the doubled period can
select the longer train. Other doubled intervals still require the H18
two-interval confirmation. A skipped grant resets detection. A new
evaluation can revoke the grant at any time.

At 25/30/50/60 grant rates a delayed poll may retain the immediately
preceding slot until one sixteenth of a step before the next target.
The final slot stays open through the existing deadline even if the
nearest-slot calculation rounds up. The request count, minimum spacing,
fresh-publication check and deadline remain unchanged. No samples are
generated by this scheduler.

### H21 native GCSV selection

The gyro service pins the finished packet clip through RELEASE. After a
successful complete GRAW2 rename (at least two rows, no reported drops
and enough path space) reply value 1 offers the GCSV capability tag.
A supporting client may open the same movie stem with .gct, drain via
WRITE_PACKETS, close and rename to .gcsv. This is the only GCSV pass. An older client may release at once.
Temporary ownership and each complete row count are checked separately.
The original .graw is never removed when a companion fails.

Each call snapshots at most 64 rows plus neighbours under the stream
lock. Formatting and card I/O occur outside that lock. Data uses native
relative request microseconds and XYZ radians per second. One output row
per publication, no fill. The compensated file adds an experimental
signed derivative of C4 through C6, with one-sided endpoints. The header identifies base or C456.
The first accepted packet latches the native video menu setting via
the C2.01 scalar getter. Use the photo mode only if the same-as-photo
flag is one. Normal (1) and Sport (2) enable compensation. Off, unknown
modes, invalid flags and read failures select base. Electronic VR is
independent. The selection is per clip, not per drain or sample. It does
not measure actuator travel or supply optical sync or a lens profile. Leave the card powered through the
last file close. The original finite packet ring remains the length limit.

### Z63 C2.01 playback and monitoring

With both video rate plugins installed, the video category shows one
recording bitrate switch. It toggles both catalog bits together and keeps
the native N-RAW, H.265 and ProRes controls separate. A split preference
from an older catalog starts disabled until explicitly turned on. A single
installed plugin retains its own switch.

The movie reader's sample-entry lookup alone dispatches apcn, apcs and
apco to the apch handler. It leaves sample-entry bytes, recorder metadata,
other codecs and the general big-endian reader untouched. The playback
classification is independent of the selected recording grade. Check
hardware decoding, seeking and thumbnails on the camera.

The C2.01 still-image UI excludes all six candidates when its HIF
classifier does not recognize an HEVC image. Only the two known selection
callers get a local HEVC classification for native SDR HIF. Classification
checks the caller, component, native marker, HEIF flag, tone and colour
code (1 or 3). It never clears existing rejection bits. List and single
readers select the small preview size (320 by 212 or 320 by 180). Views
0 through 3 use the matching 10-bit surface layout and stride. The JPEG
thumbnail path and native HLG inputs keep stock behaviour.

A paired NEF may contain an HEVC preview where the SDR JPEG reader finds
an empty field. The NEF reader and both size selectors accept the HEVC
preview only with the NEF component, native marker, HEIF flag, SDR tone
and colour code 1 or 2. These local selections leave the cached tone,
colour conversion, file bytes and decoder validation unchanged. The photo
plugin exposes SDR HEIF alone. It no longer registers crop controls or
applies aspect overrides.

The two UI sites, size selectors, NEF reader, surface selectors and
playback probes share 64 sequenced records. The common rejection path
records key halves, view, kind and the low 16 bits of the return value,
preserving the original error. Each record is best effort and has no
retry. Correlate key fragments with the original media. A path value of
3 can also be an HIF thumbnail and cannot identify the original format.
The loader writes a snapshot to alternating HIFPBA.TXT and HIFPBB.TXT
after boot reporting, when recording is inactive and the card is available.
The log can include other playback operations. A submission does not prove
a frame reached the screen. These observations do not override the decoder.

The video_color_lut switch enables the extra H.265 10-bit tone choices.
ProRes retains stock tone modes. Check the LUT route before recording.

### H22.16 bounded recording-time drain

The motion owner can opt in by sending CLIP_GET a clip request with id
zero and max_samples 64. Empty polls keep the legacy contract. An older
Port can reject the extension with FX_ARGUMENT. For the oldest named
packet clip, the extended poll begins at 512 packets and drains at most
64 packets per call to its own temporary pair. An unfinished clip retains
one lookahead for C456. The previous boundary row, first stamp and VR mode
survive each wrap. A no-clip reply reports progress in value[1].
No sample is synthesized and no video frame rate is used as a sample clock.

Only the service consumer advances tail, after a full GRAW batch write.
The stream lock covers cursor acquisition, never the card operation.
A short batch may be replayed up to three times after a verified seek to
its last confirmed byte offset. When stopped, the same poll drains the
remainder before offering the clip. FILE_OPEN hands back the owned handle
and the prewritten row count in value[1]. The header write seeks to zero.
Only complete closed temporaries may be renamed. GRAW commits first.
Its rename reply reports live CSV errors in value[2]. RELEASE can discard
unclaimed temporaries only after checking the oldest finished clip ID.

The finite ring now absorbs service latency during a live drain. A blocked
worker, missing movie name, slow storage, loss of power or withdrawal of
the media can still exhaust the ring or interrupt finalization. Inspect
the reported drops and the actual packet timestamps before using a take.

### Z63 bounded drain and menu invalidation (H22.17)

The packet poll still accepts {0, 64}. A poll drains at most four
64-packet sub-batches when behind. Each successful raw write advances
the consumer once. Each retry begins at the last confirmed boundary.
Live capture keeps one lookahead row for the centered derivative. The
ring capacity and packet representation are unchanged. A faster drain
does not set the rate at which the camera publishes measurements.

On an ordinary owner detach, only an already stopped live clip with a
valid clock, a writable application and the original media may finish.
At most 256 pending rows are handled. Panic does not run this fallback.
A failed seek or short final header can be retried at offset zero, for
three attempts in total. A failed close is never retried. RELEASE retires
descriptors and preserves confirmed live data under temporary names
when it cannot commit. An interrupted prefix is not a finished take.
Only a complete closed original can precede a finished CSV. Slot loss
invalidates the take even if another card is inserted in the same slot.
This guard relies on delivery of the stock removal or error notification.

A new LUT list invalidates unconsumed choices before the rows are reused.
During a pending native repaint, the selector must not publish a choice
against stale labels. A repeated registration on the same live binding
recovers the existing handle without allocating a duplicate row. No menu
payload or module service ABI has changed.

## C2.01 still quality in H22.20

With the RAW pre-capture picker attached and enabled, two local reads
in the still-frame builder bracket the stock 15-key read with identical
snapshots of drive, release, compression, format, tier, priority and HSFC
state. The compressed component of JPEG and RAW+JPEG in C15 through
C120 can use the selected Fine, Normal or Basic and its star flag when
HE or HE-star is active. A failed read, mismatched HSFC value, detached
picker or changed plan keeps the original result. These calls leave
the global HSFC quality key, RAW-only frames, playback text and burst
limits alone. The C modes still suspend SDR HEIF.

The optional photo service capability bit 0x4000 permits a third native
SDR format choice, HEIF Ultra. REPORT bit 0x20 requires a matching HEIF
request and the normal confirmation. The selection belongs to one
exposure. Only a matched main-image codec request can select the new
rate-control row. A recycled request invalidates its old claim, including
when native HLG takes over the same storage. A mismatch or contention
uses the stock table.

The new starting values and retry floors are 2/3 for Fine star/Fine,
5/7 for Normal star/Normal and 9/11 for Basic star/Basic. Ultra starts at
1 with the stock Fine-star byte limits, independent of the underlying
quality choice. These are control inputs. Frame history and retries can
raise the value. Previews, native HLG and the NEF payload retain their
own parameters. Ultra has no new native MakerNote enum. Check real
files, HEVC slice headers, playback and throughput on the camera.

## C2.01 high-speed shooting in H22.21

When the RAW pre-capture picker is attached and enabled, the still C15,
C30, C60 and C120 post-release readers use the stock Max branch for the
three finite d3 choices. The request reader preserves the caller's own
count. Five budget/display readers call the native calculator. The
pre-release choice, saved d3, countdown, in-flight comparison, shutter
release, busy and error stops keep their native behavior. Disable the
picker to use the stored d3 again.

Completed frames still drain through the native owner and free queue.
The RAW restore callback uses a compare/exchange on the frame's empty
owner slot. It cannot overwrite a concurrently published block. The
writer borrows the strip until the native teardown releases it. No
extra free, enlarged pool, polling loop or new RTOS lock is involved.
A running burst can consume replenished capacity. Once stock latches a
stop due to pressure, an increase in free capacity alone does not resume
that request. The pressure indicator is shared across pool modes.

Photo service capability 0x8000 permits a high-speed SDR request. REPORT
bit 0x40 requires HEIF and READY. Mode changes between STATUS and REPORT
return BUSY so the worker can retry with fresh state. The C-mode arm is
separate from the ordinary builder and from Ultra. A frame can only
select HIF after the native file-planning request matches its job, shot,
release, image area and compressed format. A single HIF does not require
a RAW plan. NEF plus HIF requires full RAW admission, including HE/HE-star
and the correct strip dimensions. Keep combo zero for the paired writer
and leave all HEVC previews to stock. The JPEG path retains its temporary
format change. Stale jobs, invalid sequences and special processing do
not acquire a new SDR token. No service structure size changed.

Hardware validation requires actual card writes, a held shutter across
the old d3 interval, release under pressure, independent decoding and
in-camera playback of both formats. Emulator completions and virtual
storage cannot establish sustained FPS or card error handling.

## C2.01 remaining exposures and burst pacing in H22.22

During a high-speed capacity refresh, the service updates only the native
planner's temporary file descriptor. It samples the quality selector twice,
compares release mode and HE settings with the current photo plan and retains
the original calculation on a mismatch. The ordinary slot assignment, file
costs, reserve, cluster rounding and publication logic still belong to the
camera. A confirmed SDR HEIF plan uses the HIF format. Ultra uses the Fine-star
budget. The capacity caller never queries a mount or waits on a settings task.
The count is a forecast and does not guarantee file sizes or a redraw interval.

The running post-release selector first consults the existing cadence service.
Only the already-enabled, attached high-speed picker and an unlimited body
request can defer further eligible slots. The first selected exposure and
the separate pre-release call are unchanged. The service reads the free
frame estimate before the working allowance, subtracts in-flight frames and
reduces the rate near exhaustion. For the 225-frame pool the divisor is
2 at 32 or fewer, 4 at 24, 8 at 18 and 16 at 14. C120 doubles these thresholds.
A replenished pool removes the extra divisor. A stall can still trigger the
original stop. There is no retry of a latched stop, allocation override or
change to the release button. Timing thresholds are experimental.

The loader saves cumulative counters in BURSTA.TXT and BURSTB.TXT after
2.5 seconds of inactivity, subject to mount, recording and power guards.
The selector never performs file I/O. A first reason of 1 means the available
count was at or below the in-flight count at the native stop branch. Another
busy flag may also have been true. A value of 2 means that capacity comparison
did not explain the branch. Neither value identifies an individual card error.
