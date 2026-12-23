# Z6III C2.01 H.265 bitrate tiers (G5 candidate)

Status: offline and host verified, candidate Port built. Item 51 adds the native video-menu row under the Extensions master switch; no real recording or camera test yet.

`camera.video.quality` v1 exposes the five H.265 target-bitrate tiers 100/60/45/30/20 percent. It scales only the target-bitrate word of the stock 36-byte H.265 quality row; frame size, frame rate, bit depth and colour are unchanged. The C2.01 takeover Port builds it by default; the Extensions master switch defaults Off and keeps stock pass-through.

## Stock request and expected words

The stock selector at `0x402FBFCC` is `b 0x4163B5C0` (`0x144CFD7D`) with `x8` = row index. It copies one row from the table at `0x42AC02FC`, 61 rows of 36 bytes. Only indices 13..60 set row word 0 to 1. Within each 24-row block, local entries 5..7 are the 8K rows (7680x4320) and are not part of this feature. The remaining 42 rows are:

| Row block | Size | Depth | Local entries |
| --- | --- | --- | --- |
| 13..17, 37..41 | 5376x3024 | 8 / 10 | 0..4 (60, 50, 30, 25, 24) |
| 21..27, 45..51 | 3840x2160 | 8 / 10 | 8..14 (120, 100, 60, 50, 30, 25, 24) |
| 28..36, 52..60 | 1920x1080 | 8 / 10 | 15..23 (240, 200, 120, 100, 60, 50, 30, 25, 24) |

Expected words for an eligible row are `row[0] == 1`, `row[1] == (width << 16) | depth`, `row[2] == height`, and a nonzero `row[7]`. The tier replaces `row[7]` with `row[7] * share / 100` using integer truncation. At 100 percent the row stays byte-identical. The 8K rows are left alone even if the selector is called with them.

The native menu codes map to the table as follows: type 2 is 8-bit, type 3 is 10-bit; size 7 is 5376x3024, size 2 is 3840x2160, size 1 is 1920x1080. The row is `13 + (type - 2) * 24` plus the local entry. This mapping matches every eligible row in the pinned image.

The second stock site is the rate-class leaf at `0x402FF284`, `bl 0x402FFA48` (`0x940001F1`). The stock code reads the rate pointer at `[caller sp + 0x18]`, chooses divisor 800 when `(rate >> 7) > 0x752`, else 400, and then divides the live `w27` and `w24` budgets. For the 200/240p class the stock value is at most `0x752`, so stock takes 400. When the stock selector key `0xA02FCD270` is 1, the gate pre-divides both budgets by 800 and multiplies by 400, so the stock 400 path gives the 800 result. The rule is `(rate >> 7) <= 0x752 && (rate >> 6) > 0xC34`. `w9` stays stock; `x0` and `x1` are restored.

## Binding

`camera.video.quality` v1 is a `FX_BIND_DEVICE` route with `STATUS` (0), `SET` (1) and `CLEAR` (2).

| Record | Layout |
| --- | --- |
| `Z63H265Status` | 40 bytes: revision, readable, writable, tier, active, last index, last source bps, last target bps, last result, applied |
| `Z63H265Set` | 12 bytes: expected revision, tier, reserved |

`ATTACH` requires a lease token and a zero cookie, then stores the cookie as the token. The first lease is the writable owner; every later lease is read-only. `SET` takes a tier 0..4 and requires the current revision plus the exact owner id, generation, token and cookie. A read-only lease can `STATUS` but gets `FX_BUSY` for `SET` and `CLEAR`. `DETACH`/`PANIC` also require the cookie; a read-only lease closes without touching the owner's tier.

The writable owner's `SET`/`CLEAR` and its cleanup are blocked while the record session is `ARMED`, `ACTIVE`, `STOPPING` or `FAULT`, or while Nikon's movie state is nonzero. Owner `DETACH`/`PANIC` returns `FX_BUSY` in that window and keeps the cookie and selected tier, so the Core can retry after the session returns to `IDLE`. This is deliberately wider than `fx_z63_record_active()` alone, which covers only `ACTIVE`; it is the candidate's independent gate until G2 exposes a shared record-window helper. The revision starts at 1, continues across reattach, and increments on every accepted change or owner cleanup.

The selector adapter calls the stock copy first and only then reads one packed atomic state word (`active << 31 | tier`) and scales the copied row. It cannot combine a stale active flag with a new tier or the reverse. It requires a valid tier, a 36-byte row, an aligned destination, and an input pointer exactly at `0x42AC02FC + 36 * index`. No stock table entry or shared request is modified in place.

## Evidence

- Host fixture: all 61 rows at five tiers, the six 8K rows, invalid rows, exact 225/440/56/480/28 Mbps tier values, all 42 menu mappings, the three rate-rule boundaries, and the binding revision/busy/detach paths.
- Image verifier: the pinned EG `24A2EE8B...` (fixture copy) has the exact selector word, rate word, 42 eligible rows, all 42 menu mappings, and 23 G10 stock call sites. Report: `out/fenestra-v1-next/h265/h265-image-verify.json`.
- Candidate Port: 75,808 bytes, SHA-256 `58460013...`, 39 routes, Core `e49099dd...`, BOOT `dd5dd815...`. The route table contains `0x402FBFCC,0x144CFD7D,0` and `0x402FF284,0x940001F1,1`. The default build remains 37 routes and does not compile the service.
- Private QEMU boot smoke: fresh raw group card with the candidate Port reached `stage=8/result=0`, journal 2, worker count 1, guard 1. The installer rejects a route whose preimage differs, so this also confirms both H.265 preimages were accepted. No menu action, encoding request, or recording key was driven.

## Still open

- The Item 51 native menu row publishes the five tiers under `Video recording > H.265 quality`; QEMU selection is still pending.
- No real encoder request, output bitrate, file, playback star, audio or remaining-time check exists.
- 45, 30 and 20 percent have host arithmetic only; they have not been recorded even in an emulator.
- The 200/240p threshold path is built and host checked but not driven at runtime.
- Real-length clips, heat, card throughput and camera acceptance remain.

## G10 H.265 3:2 reuse

The Fenestra Open Gate session already reserves four stock slots at `0xBB5600` (`open_count=4`) and restores the five-slot `0x9F3400` reservation on stop, using the same `0x40E705BC` id 0x50 reservation. G10 H.265 3:2 can reuse that session and reservation as follows:

1. Keep the stock H.265 file type and size code (`2` = 3840x2160 for 8/10-bit, `7` = 5376x3024 for the 10-bit large class) and add the 30/25/24 pair as the stored 3:2 choice. This is the same rule as the existing Open Gate stored word.
2. In the four-slot session, override the class pair `0x4105A6EC` for class 2 to `{3840, 2560}`; for the large class, class 7 to `{4800, 3200}`, and require the id 0x49 encoder input surface to be at least `0xE10000`.
3. Patch the encoder table writer `0x40C71E68` at the registration `0x40CC56A0` and builder `0x40CC4E60` descriptors from the stock UHD/5.4K values to the taller rows, and map the stop surface class (`0x40E5AD54`) from 2560 rows to class 2 and 3200 rows to class 0.
4. Apply the five-tier row scaling to the underlying stock row before the taller geometry is used. The tier row remains the stock UHD/5.4K row, so the tier arithmetic does not change; the encoder budget must include the taller rows.

The remaining gates are the native 3:2 menu/i-menu entries, the stored-choice record, the id 0x49 surface check, and the real sensor/encoder acceptance. The 4800x3200 class has only about 2 MB of calculated encoder-memory margin and froze in 2 of 20 emulator runs at that size; 50/60p is not built. Fenestra's current Open Gate path does not yet patch the class pair, the encoder descriptors, the stop class, or the stored choice, so G10 is documented here but not implemented in this candidate.

## License

The implementation, tests and this note are Fenestra project material under PolyForm Noncommercial 1.0.0 with the photography exception in `EXCEPTIONS.md`. The stock addresses, row layout and tier percentages are behavior facts checked against the pinned image. The comparison source is RdWing `z63patch` v0.2.1-c201 at `9ccef10`, `docs/features/h265-quality.md`, AGPL-3.0-only. No z63patch source, table data or build artifact is copied into this tree.
