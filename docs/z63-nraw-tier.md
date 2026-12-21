# Z6III C2.01 N-RAW extended tier

This is an experimental, WLM-owned N-RAW tier and 6K open-gate safety cap.
It adds one stock budget route and one service binding; it does not install
an encoder, DMA or writer, and it does not claim a real N-RAW recording.

Item 51 also adds the native `Video recording > N-RAW quality` menu under
the Extensions master switch. That menu path maps High/Fine/Normal/Basic to the
absolute budget indices 2/1/7/0 (with the existing 6K Open Gate cap); the
lease-owned mapping below is kept for WLM callers. See
[the Item 51 note](z63-item51.md) for the preimages and current limits.

## Stock facts

- Budget function `0x40E67D0C`; the two observed call sites are
  `0x40E678C4` and `0x40E67A4C`. The request carries the movie N-RAW type
  (`10`) at `+0`, a primary buffer pointer at `+0x30` with `u16` width at
  `+0x1A` and height at `+0x1C` (or a secondary pointer at `+0x80` with
  dims at `+0x78`), and the factor index at `+0xB8`.
- Factor table `0x45501514` = `10,20,30,40,50,60,70,15,25` (1.0 to 7.0
  bit/px in tenths; index 7 is 1.5, index 8 is 2.5). Stock computes
  `factor * width * height / 80`, rounded to 512 bytes for type 10.
- Slot allocator `0x41043EAC` reserves `0x0F6800` at `[+0x38]` and sets the
  bitstream destination `[+0x58]`; the ring slot is `0x767600`, leaving
  `0x670E00` (6,753,792) usable bytes.
- At 6060x4040 the 2.5 factor (index 8) is 7,650,816 bytes and overshoots
  the usable region by 897,024; the 2.0 factor (index 1) is 6,120,960.

## Service

`z63.nraw.tier` v1 (`FX_BIND_DEVICE`, `FX_CALL_DEVICE`) is owned by the same
lease model as the record session:

- `STATUS` returns phase, tier, owner/generation, bound and the last budget
  request's type, dims, index, bytes, stock result and cap flag.
- `SET` accepts tier `0..3` (Basic, Fine, Normal, High); only the owning
  lease may set it.
- `CLEAR` restores stock pass-through.

`src/platform/z63_c201/nraw.c` applies the tier only when the lease is
bound:

- Fine maps stock High (`index 2`) to `index 1`.
- Basic maps stock Normal (`index 7`) to `index 0`.
- High leaves stock High for 16:9 and uses `index 8` for 6K open gate.
- At 6K open-gate dims any planned index whose bytes exceed 6,753,792 is
  lowered to `index 1`; the request's `+0xB8` is the only stock memory
  written.

The route gate is `fx_z63_nraw_budget_gate`; it replaces the two stock BL
sites and calls the stock budget exactly once. Without a bound lease, a
non-type-10 request, or non-6K dims, the gate is a pure stock pass-through.
The buffer pointer and dims are read-only in the route; the cap only limits
the factor index.

## Index lifetime

The stock budget reads the factor index at `+0xB8` at `0x40E67E24` and
writes the computed bytes to the request at `+0x88`. Disassembling
`0x40E67D0C..0x40E67FE8` shows a leaf with a `0x80`-byte frame: it reads the
request only up to `+0xB8` (`+0x00`, `+0x10`, `+0x18/0x1A/0x1C`, `+0x22/0x24`,
`+0x30`, `+0x74`, `+0x78/0x7A`, `+0x80`, `+0xB4`, `+0xB8`, plus the secondary
geometry at `+0x80`), performs exactly one request store (`str w9, [x0, +0x88]`
at `0x40E67EE4`), returns through `0x40E67FE8` with `x0` untouched, and passes
every other output through `x2`/`x3`.

The adapter therefore never writes the caller's request. When the plan lowers
the index it copies `0xC0` bytes of the request to a stack buffer, sets
`+0xB8 = planned` in the copy, calls stock with the copy, copies the single
32-bit `+0x88` result back, and maps the returned pointer back to the caller's
request. The copy is 8-byte aligned, so the `u16`/`u32`/`x8`/`s0` field reads
keep their alignment. Stack: the gate wrapper is `0x10`, `fx_z63_nraw_budget`
is `0x140` (the `0xC0` copy plus spills) and stock itself is `0x80`; there is
no recursion and the peak added on top of the caller is `0x1C0`. Nothing is
shared between two calls, so concurrent calls on the same request cannot see
each other's lowered index and no call waits. When the plan does not lower the
index, the caller's own request is passed through unchanged.

The Port records both the applied index (`last_index`) and the caller's input
(`source_index`), and counts copy calls in `gate_copies`.

`+0x88` is the one field stock writes. The copy parks `0xFFFFFFFF` there and
the gate writes the value back only if stock produced one, so a snapshot taken
while another call updated the caller's `+0x88` is never replayed.

This lets a caller reuse the same request safely:

- with Fine and index `8`, the stock call sees `1` on the copy and returns
  6,120,960 bytes; the caller's request still carries `8`;
- after `CLEAR`, the same request still carries `8`, so stock returns
  7,650,816 bytes;
- a request without a primary/secondary buffer is a stock diagnostic path
  and keeps its index.

Both call sites are patched at runtime: the instructions at `0x40E678C4`
(primary) and `0x40E67A4C` (secondary) decode as BL to the same gate.

## Binding ownership

The binding is claimed atomically. `nraw_attach_locked` runs under a CAS
spinlock (`FxZ63Nraw.lock`, 64 attempts) and refuses with `FX_BUSY` while
`bound` is set; it never overwrites the live `owner`, `generation`, `lease`,
`token` or `tier`. A failing claim leaves the first owner's state untouched,
and every ATTACH/DETACH/PANIC/CALL takes the same lock.

The budget callback does not take that lock at all. It reads `bound` and
`tier` as atomics, so a lock held by another task can never turn an active cap
into a stock pass-through: the first version did exactly that and handed
`index 8` (7,650,816 bytes) to stock while Fine was active.

The counters in the same block are `attach_ok` (`+0x40`) and `attach_busy`
(`+0x44`); the status ABI is unchanged.

There is no shared index write left to coordinate: a lowered call uses its own
copy, so a second stock call on the same request cannot observe the uncapped
value and there is nothing to wait for.

- ATTACH with a non-zero cookie is still rejected before the claim, so the
  `FX_BUSY` above only applies to a second owner that arrives with its own
  zero cookie.
- DETACH and PANIC reject a wrong cookie or a non-owning owner with
  `FX_STALE`. The owner's DETACH clears the binding and returns the cookie to
  zero; the owner's PANIC clears the binding and tier but keeps the cookie,
  because panic is not a detach acknowledgement. Either way the budget gate
  is back to stock pass-through on the next call.
- After DETACH (or PANIC plus DETACH) a new owner can bind again, and the same
  owner can rebind with a new token. A stale token is `FX_STALE`, not a
  rebind.
- The budget callback only acts while `bound` is set, so it applies the tier
  during the lease and stops applying it the moment the lease is released.

`examples/nraw_tier/module.c` treats an `FX_BUSY` reply to OPEN as a hard
failure (return `4`) instead of retrying; SET/CLEAR/STATUS keep retrying
`FX_BUSY`. Before that change a second same-service WLM re-issued OPEN until
the run ended (`attach_busy=979`, `nraw/run9`); with the change the second
WLM is refused once and exits (`attach_busy=1`, `nraw/run16`).

## WLM

`examples/nraw_tier/module.c` is a portable services-ABI WLM. It opens
`z63.nraw.tier`, sets Fine, reads STATUS, holds for 600 worker ticks, then
clears the tier. It is the normal journal/worker path, not a debugger-only
activation.

Two copies of that WLM (`nraw_a.wlm`, `nraw_b.wlm`) on the same card exercise
the same-service conflict through the normal journal: owner 1 binds, owner 2
is refused, owner 1 keeps `stage=4` and `binding=0x1000000010001` and later
reaches `stage=7` after CLEAR. A record WLM and an N-RAW WLM on the same card
are a different pair of services and still start as two workers.

## Verification

- `tests/z63_nraw_tier_fixture.c` checks the 6K bytes (7,650,816 and
  6,120,960), the cap to index 1, Fine/Basic mapping, non-6K and non-type-10
  pass-through, and the owner/non-owner service path.
- QEMU: the WLM sets the tier; the probe calls
  `fx_z63_nraw_budget_gate` with a synthetic type-10 6060x4040 request and
  reads the request index, stock bytes (the budget's `x2+0x10` output and
  the request's `+0x88`), the Port's last-request record and the WLM STATUS.
  It then clears the tier and repeats the gate on the same request as a
  stock pass-through.
- `nraw/run16` is the current binding evidence: journal status 2, two
  admitted workers, `attach_ok=1`, `attach_busy=1`, owner 2 stopped with
  result 10, owner 1 `stage=4` then `stage=7`, capped bytes 6,120,960 during
  the lease and 7,650,816 after CLEAR. `nraw/run9` is the negative control
  for the old retry loop.
- `nraw/run17` repeats the same card path on the lock-free budget gate
  (Port `bd37250b...`, gate `0x401e3ce8`), `nraw/run20` on the first copy
  gate (Port `c6ea8fc0...`) and `nraw/run22` on the current gate
  (Port `1f62e29d...`, gate `0x401e3c58`, `gate_copies=1`), all with identical
  numbers and the gate returning the caller's request pointer
  (`result=0xa1f000000`) with `+0xB8` still `8`.
- The host fixture holds `FxZ63Nraw.lock` before a Fine 6060x4040/index 8
  call and asserts stock still receives `1`; while the stock call is in
  flight it asserts the caller's `+0xB8` is still `8`, re-enters the gate on
  the same request (the inner call returns the caller's pointer and stock sees
  `1` again) and keeps the 4K index unchanged for both Fine and High.
- `repro/budget-overlap-fixture.c` runs three threads: owner A on one request
  plus B and C on a second request, all inside stock at once. The copy gate
  reports `stock_indices=1,1,1 final_indices=8,8`; the previous shared-write
  version reported `1,1,8`.
- The probe reads the WLM state by locating the binding value in the
  `image+0x3880` window; the fixed `image+0x39A0` fallback only applies to
  the record module's layout. The N-RAW counters are read at
  `port_state+0x110+0x40/0x44`.

## Ring allocation and lease boundary

The stock slot allocator `0x41043EAC` is called from `0x40E70518` and
`0x40E7053C`; its objects are stored at `0xA03D2C808` and `0xA03D2C810`.
It sets object `+0x38` to the aligned ring base and `+0x58` to
`base + 0x0F6800`. The ring slot is `0x767600`, so the region from `+0x58` to
the next slot is `0x670E00` (6,753,792). The release loop at
`0x40E70A4C`/`0x40E70A58` calls `0x41043F4C`, which frees via
`0x4103EB20`.

The allocator's descriptor is a different stock structure (it reads `+0x380`,
`+0x390`, `+0x3A8`, `+0x394`, `+0xD10`, etc.), not the budget request. The
shared budget is the `0x670E00` region: the capped 6K budget (6,120,960) is
below it, and the allocator's `+0x58` offset leaves the same region. A live
allocation/release was driven by a diagnostic call with a zeroed stock
descriptor: object `0xA17F43350` returned `+0x38=0xA280B9200` and
`+0x58=0xA281AFA00` (difference `0x0F6800`), release returned `1`; a second
call returned a different object with the same difference and release `1`.
That pair is a diagnostic call, not the recording path: it enters
`0x41043EAC`/`0x41043F4C` directly with a zeroed descriptor and never runs
the stock request builder, the encoder or the writer. The stock record path
calls the same allocator from `0x40E70518` and `0x40E7053C`; a live
record/N-RAW clip that reaches those call sites is still user-only.

Two normal WLMs can coexist: a card with `record.wlm` and `nraw.wlm` reports
`worker_count=2`. The record lease was `0x2000000010001` (owner 2) while the
NRAW Fine lease was `0x1000000010001` (owner 1); the budget gate applied the
cap while the record session was ARMED, and the record STOP did not change
the NRAW tier. Non-owner SET/STOP and DETACH remain rejected by the host
fixtures.

## Remaining gates

- Live slot allocation/release and `+0x38`/`+0x58` are proven by a diagnostic
  call; the full encoder request, the stock record start path and a WLM-driven
  allocator remain open.
- The G2 menu rows, real encoder/DMA/writer, real N-RAW clips, playback
  naming and a physical camera remain open. No record key, physical card,
  flash or push is used.
